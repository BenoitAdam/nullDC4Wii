#include "types.h"
#include "maple_if.h"
#include "maple_helper.h"
#include "maple_devs.h"
#include "maple_cfg.h"
#include "wii/wii_ingame_menu.h" // suppress guest input while the overlay is open

// ============================================================================
// Per-device update function declarations.
// Each lives in its own .cpp file in plugs/drkMapleDevices/.
// ============================================================================
void UpdateInputState(u32 port);        // Standard controller  (drkMapleDevices.cpp)
void UpdateLightGunState(u32 port);     // Light gun            (drkMapleLightGun.cpp)
void UpdateMaracasState(u32 port);      // Maracas              (drkMapleMaracas.cpp)
void UpdateKeyboardState(u32 port);     // Keyboard             (drkMapleKeyboard.cpp)
void UpdateFishingRodState(u32 port);   // Fishing rod          (drkMapleFishingRod.cpp)
void UpdateMouseState(u32 port);        // Mouse                (drkMapleMouse.cpp)

// Jump Pack rumble output (drkMapleRumble.cpp)
extern "C" void Rumble_Set(int port, float power, float inclination, unsigned int duration_ms);

// Init functions — called once before the emulator starts
void InitControllers(void);
void InitLightGun(void);
void InitMaracas(void);
void InitKeyboard(void);
void InitFishingRod(void);
void InitMouse(void);

// Controller type selection set by main.cpp options menu
extern "C" int get_controller_type();  // 0=standard 1=lightgun 2=maracas 3=keyboard 4=fishing 5=mouse 6=racing 7=arcade stick

extern u16 kcode[4];
extern u32 vks[4];
extern s8  joyx[4], joyy[4];
extern u8  rt[4], lt[4];

// ----------------------------------------------------------------------------
// Helper: convert signed axis value [-128..127] to unsigned byte [0..255]
// Center (0) maps to 0x80.
// ----------------------------------------------------------------------------
static inline u8 SignedToByte(s8 val)
{
	return static_cast<u8>(static_cast<s32>(val) + 128);
}

// ----------------------------------------------------------------------------
// DispatchUpdateInputState
// Calls the correct platform update function for the active controller type.
// The keyboard device calls GetInput(nullptr) and reads its own report
// separately, so we handle that gracefully too.
// ----------------------------------------------------------------------------
static void DispatchUpdateInputState(u32 port)
{
	switch (get_controller_type())
	{
	case 1:  UpdateLightGunState(port);   break;
	case 2:  UpdateMaracasState(port);    break;
	case 3:  UpdateKeyboardState(port);   break;
	case 4:  UpdateFishingRodState(port); break;
	case 5:  UpdateMouseState(port);      break;
	default: UpdateInputState(port);      break;
	}
}

// ----------------------------------------------------------------------------
// MapleConfigMap
// Bridges the platform's raw input globals into the PlainJoystickState format
// expected by the Maple device layer.
//
// For the keyboard device, GetInput() is called with pjs=nullptr just to
// trigger the platform scan; the actual key report is read via
// GetKeyboardReport() directly in maple_keyboard::dma().
// ----------------------------------------------------------------------------
struct MapleConfigMap : IMapleConfigMap
{
	maple_device* dev;

	explicit MapleConfigMap(maple_device* dev) : dev(dev) {}

	void GetInput(PlainJoystickState* pjs) override
	{
		if (!dev)
			return;

		// Soft-reset combos from the overlay SYSTEM page. Advancing the combo
		// here, once per main-controller poll, keeps it in step with exactly
		// how often the guest samples the pad. Only player 1 (bus 0) is driven.
		u16  inject    = 0xFFFF;
		bool injecting = false;
		if (dev->bus_port == 5 && dev->bus_id == 0)
			injecting = InGameMenu_GetInjectedKcode(dev->bus_id, &inject) != 0;

		// The in-game overlay owns the pad while it is open (or while the
		// button that closed it is still held): report a neutral controller so
		// menu navigation never leaks into the game. The keyboard path
		// (pjs == nullptr) still has to dispatch so UpdateKeyboardState() can
		// clear the key report it exposes.
		if (InGameMenu_SuppressInput())
		{
			if (!pjs)
			{
				DispatchUpdateInputState(dev->bus_id);
				return;
			}

			// PlainJoystickState's constructor is exactly the neutral state:
			// kcode = 0xFFFF (nothing pressed), joy = 0x80 (centered),
			// triggers = 0 (released). Assign rather than zeroing the fields,
			// because 0 on an axis is full deflection, not centered.
			*pjs = PlainJoystickState();

			// A soft-reset injection must still reach the game even though the
			// menu/hold-off would otherwise neutralise the pad.
			if (injecting)
				pjs->kcode = inject | 0xF901;
			return;
		}

		DispatchUpdateInputState(dev->bus_id);

		// Keyboard: caller passes nullptr — nothing else to fill in here.
		if (!pjs)
			return;

		// kcode is active-low; bits 0 and 8 and 11-15 are reserved by the
		// Maple protocol. OR them in so they always read as "not pressed".
		// Bit layout: F901 = 1111 1001 0000 0001
		pjs->kcode = kcode[dev->bus_id] | 0xF901;

		// While the soft-reset combo runs, use the injected mask verbatim so
		// the release gap is a true release (no held real button leaks in).
		if (injecting)
			pjs->kcode = inject | 0xF901;

		pjs->joy[PJAI_X1] = SignedToByte(joyx[dev->bus_id]);
		pjs->joy[PJAI_Y1] = SignedToByte(joyy[dev->bus_id]);
		// X2/Y2 not driven by this source; leave them centered (set in ctor).

		pjs->trigger[PJTI_R] = rt[dev->bus_id];
		pjs->trigger[PJTI_L] = lt[dev->bus_id];
	}

	void SetImage(void* /*img*/) override
	{
		// VMU screen image upload — not implemented for Wii input backend
	}

	void SetVibration(float power, float inclination, u32 duration_ms) override
	{
		// Jump Pack in this player's slot: rumble the player's pads.
		if (dev)
			Rumble_Set(dev->bus_id, power, inclination, duration_ms);
	}
};

// ----------------------------------------------------------------------------
// Device factory helpers
// ----------------------------------------------------------------------------

// Creates a single Maple device, wires up its config map, and registers it.
static bool mcfg_Create(MapleDeviceType type, u32 bus, u32 port)
{
	maple_device* dev = maple_Create(type);
	if (!dev)
		return false;

	dev->Setup(maple_GetAddress(bus, port));
	dev->config = new MapleConfigMap(dev);
	dev->OnSetup();
	MapleDevices[bus][port] = dev;
	return true;
}

// ----------------------------------------------------------------------------
// mcfg_GetControllerDeviceType
// Maps the user-facing controller type integer to the correct MapleDeviceType.
// ----------------------------------------------------------------------------
static MapleDeviceType mcfg_GetControllerDeviceType()
{
	switch (get_controller_type())
	{
	case 1:  return MDT_LightGun;
	case 2:  return MDT_Maracas;
	case 3:  return MDT_Keyboard;
	case 4:  return MDT_FishingRod;
	case 5:  return MDT_Mouse;
	case 6:  return MDT_RacingController;
	case 7:  return MDT_AsciiStick;
	default: return MDT_SegaController;
	}
}

// ----------------------------------------------------------------------------
// mcfg_InitSpecialDevice
// Calls the one-time hardware init for whichever special device is selected.
// Safe to call for the standard controller too (InitControllers already
// existed before this system was added).
// ----------------------------------------------------------------------------
static void mcfg_InitSpecialDevice()
{
	switch (get_controller_type())
	{
	case 1:  InitLightGun();    break;
	case 2:  InitMaracas();     break;
	case 3:  InitKeyboard();    break;
	case 4:  InitFishingRod();  break;
	case 5:  InitMouse();       break;
	default: InitControllers(); break;
	}
}

// g_player_count is set by main.cpp options menu before EmuMain() is called.
extern "C" int get_player_count();

// What sits in expansion slot 2 of a standard controller: 0=VMU, 1=Jump Pack,
// 2=Microphone (player 1 only: there is one USB microphone, and one stream).
extern "C" int get_slot2_preset();

static MapleDeviceType mcfg_Slot2Device(u32 bus)
{
	switch (get_slot2_preset())
	{
	case 1:  return MDT_PurupuruPack;
	case 2:  return bus == 0 ? MDT_Microphone : MDT_SegaVMU;
	default: return MDT_SegaVMU;
	}
}

// ----------------------------------------------------------------------------
// mcfg_CreateDevices
// Instantiates the correct Maple devices for all active player slots.
//
// Device layout per player:
//   port 5 = main controller (sub-device slot for the bus root)
//   port 0 = VMU slot A1
//   port 1 = VMU slot A2  (only for standard controller)
//
// Special devices (light gun, maracas, keyboard, fishing rod, mouse) do not use
// VMUs — the real DC peripherals didn't expose VMU slots either.
//
// Maracas note:
//   Each DC port represents one "player" who uses 2 Wiimotes physically.
//   The maracas device for bus N (player N+1) needs Wiimotes 2N & 2N+1, so
//   2 Wiimotes per player total are required in maracas mode (up to 8 for
//   4-player mode).
// ----------------------------------------------------------------------------
void mcfg_CreateDevices()
{
	MapleDeviceType ctrlType = mcfg_GetControllerDeviceType();
	// The Racing Controller and the arcade stick have VMU slots like the standard
	// pad (a racing game still has to save), the other special devices do not.
	bool isStandard = (ctrlType == MDT_SegaController ||
	                   ctrlType == MDT_RacingController ||
	                   ctrlType == MDT_AsciiStick);

	// One-time hardware / data-format initialisation
	mcfg_InitSpecialDevice();

	// --- Bus 0 : Player 1 ---
	mcfg_Create(ctrlType,       0, 5);  // Main controller

  // Claude Comment this : (probably wrong, because official lightgun has VMU)
	// VMUs only for standard controller — special devices (lightgun, maracas,
	// keyboard, fishing rod) have no VMU slots on real hardware.
	// maple_GetAttachedDevices() reports sub-port occupancy to the DC SH4; if a
	// VMU is present here for a lightgun port, the DC sees lightgun+VMU which is
	// an invalid configuration and games (e.g. Confidential Mission) reject it.
	if (isStandard)
	{
		mcfg_Create(MDT_SegaVMU, 0, 0);  // VMU slot A1
		mcfg_Create(mcfg_Slot2Device(0), 0, 1);  // slot A2: VMU or Jump Pack
	}

	// --- Buses 1-3 : Players 2-4 (when 2/3/4-player mode is active) ---
	int players = get_player_count();
	for (u32 bus = 1; bus < (u32)players && bus < 4; bus++)
	{
		mcfg_Create(ctrlType,     bus, 5);
		if (isStandard)
		{
			mcfg_Create(MDT_SegaVMU, bus, 0);
			mcfg_Create(mcfg_Slot2Device(bus), bus, 1);
		}
	}
}

void mcfg_DestroyDevices()
{
	for (int bus = 0; bus < 4; bus++)
	{
		for (int port = 0; port < 6; port++)
		{
			if (MapleDevices[bus][port])
			{
				delete MapleDevices[bus][port];
				MapleDevices[bus][port] = nullptr;
			}
		}
	}
}