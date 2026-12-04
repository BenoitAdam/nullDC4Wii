#include "gdromv3.h"

#include "plugins/plugin_manager.h"
#include "dc/mem/sh4_mem.h"
#include "dc/mem/memutil.h"
#include "dc/mem/sb.h"
#include "dc/sh4/dmac.h"
#include "dc/sh4/intc.h"
#include "dc/sh4/sh4_registers.h"
#include "dc/asic/asic.h"
#include "dc/sh4/sh4_sched.h"   // SCHED preset: deadline-ordered GD-DMA completion
#include "plugs/drkPvr/frame_prof.h" // FRAME_PROF: disc bucket

// SCHED preset (wii/main.cpp): route the GD-ROM DMA end IRQ through the unified
// deadline scheduler so it fires in true order relative to the other DMA/render
// completions, instead of synchronously from the coarse Slow-update tier.
extern "C" int get_sched_preset();

// Scheduler id + callback for the deferred GD-ROM DMA end interrupt. Registered
// in gdrom_reg_Init(); armed at transfer completion when the preset is on.
static int gdrom_dma_schid = -1;

// ---------------------------------------------------------------------------
// GDROM_DELAY preset (wii/main.cpp): how fast the GD-DMA is allowed to move
// data, in KB/s. 0 = off, the legacy behaviour.
//
// Legacy moves up to 32000 bytes every SlowUpdate. SlowUpdate runs every
// s_timeslice * s_slow_period cycles -- 7168 on ACCURATE -- so at 200 MHz that
// is ~27900 calls a second, i.e. about 890 MB/s. A real GD-ROM drive sustains
// roughly 1.8 MB/s. We are ~500x too fast, and the DMA-end interrupt therefore
// arrives ~500x too early: Marvel vs Capcom 2's 816-sector stage load finishes
// in 1.9 ms of emulated time instead of ~930 ms.
//
// That matters for the same reason RENDER_DELAY matters, and for the same game:
// MvC2 paces itself off interrupt arrival, and an interrupt that lands three
// orders of magnitude early desynchronises whatever was supposed to still be in
// flight. Emulators that model drive speed do not show its stage-2 failure.
//
// The budget is credited from elapsed SH4 cycles (gdrom_CreditCycles, called
// from SlowUpdate) and spent by the transfer below, so the pacing follows the
// emulated clock and scales correctly under the SH4_CLOCK underclock preset.
// ---------------------------------------------------------------------------
extern "C" int get_gdrom_delay();

static u32 s_gd_budget = 0;	// bytes the drive may still move right now

static void gdrom_spinup_tick(u32 cycles);	// GDROM_SPINUP, next to gd_setdisc()

void gdrom_CreditCycles(u32 cycles)
{
	// GDROM_SPINUP: the same emulated-clock tick runs the no-disc spin-up timer.
	gdrom_spinup_tick(cycles);

	const int kbps = get_gdrom_delay();
	if (kbps <= 0)
	{
		s_gd_budget = 0;
		return;
	}

	s_gd_budget += (u32)(((u64)cycles * (u64)kbps * 1024ull) / (u64)SH4_CLOCK_EFF);

	// An idle drive must not bank credit and then burst through a whole read the
	// instant one is issued -- that would reproduce the very behaviour this
	// preset exists to stop. One legacy chunk is as far ahead as it may get.
	if (s_gd_budget > 32000u)
		s_gd_budget = 32000u;
}

// Small DMA-finish latency (SH4 cycles). Only needs to be >0 so the completion
// passes through the ordered queue rather than firing inline; the exact value
// isn't load-bearing for ordering.
#define GDROM_DMA_IRQ_DELAY 200

static int gdrom_dma_end_cb(int tag, int sch_cycl, int jitter)
{
	asic_RaiseInterrupt(holly_GDROM_DMA);
	return 0;   // single-shot
}

extern "C" int get_debug_loop();
extern "C" int get_debug_gdrom();
extern "C" int get_cdda_pause_fix_preset();   // wii/main.cpp, CDDA_PAUSE_FIX
extern "C" int get_gdrom_stat_fix_preset();   // wii/main.cpp, GDROM_STAT_FIX
extern "C" int get_gdrom_071_status_preset();// wii/main.cpp, GDROM_071_STATUS (bisect)
extern "C" int get_gdrom_hang_fix_preset();   // wii/main.cpp, GDROM_HANG_FIX
extern "C" int get_cdda_state_fix_preset();   // wii/main.cpp, CDDA_STATE_FIX

enum gd_states
{
	//Generic
	gds_waitcmd,
	gds_procata,
	gds_waitpacket,
	gds_procpacket,
	gds_pio_send_data,
	gds_pio_get_data,
	gds_pio_end,
	gds_procpacketdone,

	//Command spec.
	gds_readsector_pio,
	gds_readsector_dma,
	gds_process_set_mode,
};

struct
{
	u32 start_sector;
	u32 remaining_sectors;
	u32 sector_type;
} read_params;

struct
{
	u32 index;
	union
	{
		u16 data_16[6]; //*WATCH* this is in native-endian form ..
		u8 data_8[12];
		//Spi command structs
		union
		{
			struct
			{
				u8 cc;

#if HOST_ENDIAN==ENDIAN_LITTLE
				u8 prmtype	: 1 ;
				u8 expdtype	: 3 ;
				//	u8 datasel	: 4 ;
				u8 other	: 1 ;
				u8 data		: 1 ;
				u8 subh		: 1 ;
				u8 head		: 1 ;
#else
				u8 head		: 1 ;
				u8 subh		: 1 ;
				u8 data		: 1 ;
				u8 other	: 1 ;
				u8 expdtype	: 3 ;
				u8 prmtype	: 1 ;
#endif

				u8 block[10];
			};

			struct
			{
				u8 b[12];
			};
		}GDReadBlock;
	};
} packet_cmd;

//Buffer for sector reads [ dma ]
struct
{
	u32 cache_index;
	u32 cache_size;
	u8 cache[2352*32];	//up to 32 sectors
} read_buff;

//pio buffer
struct
{
	gd_states next_state;
	u32 index;
	u32 size;
	u16 data[0x10000>>1];	//64 kb
} pio_buff;

u32 set_mode_offset;
struct
{
	u8 command;
} ata_cmd;

// CDDA_STATE_FIX: Flycast's four audio states. `playing` stays the "audio is
// being output" flag every reader uses, kept equal to (status == CDDA_PLAYING).
enum { CDDA_NOINFO = 0, CDDA_PLAYING, CDDA_PAUSED, CDDA_TERMINATED };

// Named so CDDA_CLOCK = REAL TIME can keep a read-ahead copy (gdrom_cdda_rt_*).
struct cdda_state
{
	bool playing;
	u8   status;	// CDDA_STATE_FIX, see the enum above
	u32 repeats;
	union
	{
		u32 FAD;
		// Not the FAD's bytes on either endian (B0 is bits 31-24 on big endian,
		// the LOW byte on little endian). GDROM_STAT_FIX shifts FAD instead.
		struct
		{
			u8 B0;		//msb
			u8 B1;		//midle byte
			u8 B2;		//lsb
		};
	}CurrAddr,EndAddr,StartAddr;
} cdda;

// GDROM_STAT_FIX: which position REQ_STAT / GET_SCD report. The CD-DA head from
// a CD_PLAY on (playing or paused), the last data sector read from the next
// CD_READ on -- Flycast's rule, without its separate paused state.
static bool s_cdda_pos_valid = false;

static u32 gd_report_fad()
{
	// CDDA_STATE_FIX: Flycast's exact rule, now that a paused state exists.
	if (get_cdda_state_fix_preset())
	{
		if (cdda.status == CDDA_PLAYING || cdda.status == CDDA_PAUSED)
			return cdda.CurrAddr.FAD;
		return read_params.start_sector ? read_params.start_sector - 1 : 150;
	}
	if (s_cdda_pos_valid || cdda.playing)
		return cdda.CurrAddr.FAD;
	return read_params.start_sector ? read_params.start_sector - 1 : 150;
}


gd_states gd_state;
DiscType gd_disk_type;
/*
	GD rom reset -> GDS_WAITCMD

	GDS_WAITCMD -> ATA/SPI command [Command code is on ata_cmd]
	SPI Command -> GDS_WAITPACKET -> GDS_SPI_* , depending on input

	GDS_SPI_READSECTOR -> Depending on features , it can do quite a few things
*/
u32 data_write_mode=0;

//Registers
	u32 DriveSel;
	GD_ErrRegT Error;
	GD_InterruptReasonT IntReason;
	GD_FeaturesT Features;
	GD_SecCountT SecCount;
	GD_SecNumbT SecNumber;

	GD_StatusT GDStatus;

	union
	{
		struct
		{
		u8 low;
		u8 hi;
		};
		//u16 full;
		u16 Get() { return low | (hi<<8); }
		void Set(u16 v) { low=(u8)v; hi=v>>8; }
	} ByteCount;

//end

void nilprintf(...){}

#define printf_rm nilprintf
#define printf_ata nilprintf
#define printf_spi nilprintf
#define printf_spicmd printf

// One sector of CD-DA progress on `c`: the position moves on, then the end of
// the play stops it or starts the next repeat. `drive` = c is the drive the
// game sees, so a stop also sets the drive status it reads; the CDDA_CLOCK
// read head below runs the same rule on its own copy and touches nothing else.
static void cdda_advance(cdda_state& c, bool drive)
{
	c.CurrAddr.FAD++;
	// CDDA_STATE_FIX (Flycast libCore_CDDA_Sector): end on >=, so a play whose
	// end lies behind its position still stops; the drive then PAUSEs and the
	// audio status reads "ended normally" (GET_SCD 0x13).
	const bool state_fix = get_cdda_state_fix_preset() != 0;
	if (state_fix ? c.CurrAddr.FAD>=c.EndAddr.FAD : c.CurrAddr.FAD==c.EndAddr.FAD)
	{
		if (c.repeats==0)
		{
			//stop
			c.playing=false;
			if (state_fix)
			{
				c.status=CDDA_TERMINATED;
				if (drive)
					SecNumber.Status=GD_PAUSE;
			}
			else if (drive)
				SecNumber.Status=GD_STANDBY;
		}
		else
		{
			//Repeat ;)
			if (c.repeats!=0xf)
				c.repeats--;
			c.CurrAddr.FAD=c.StartAddr.FAD;
		}
	}
}

void FASTCALL gdrom_get_cdda(s16* sector)
{
	//silence ! :p
	if (cdda.playing)
	{
		libGDR_ReadSector((u8*)sector,cdda.CurrAddr.FAD,1,2352);
		cdda_advance(cdda, true);
	}
	else
	{
		memset(sector,0,2352);
	}
}

// ---------------------------------------------------------------------------
// CDDA_CLOCK = REAL TIME (plugs/nullAICA/sgc_if.cpp cdda_rt_pump, and the CD
// voice in wii/wii_audio.cpp). The CD audio plays on its own ASND voice at
// 44.1 kHz of REAL time, the way the real drive streams it, instead of being
// pulled once per 588 emulated AICA samples -- so a game running at 80% keeps
// its CD music at full tempo and pitch. A voice needs audio queued ahead, so
// the drive is split in two:
//   s_cdda_head - the read head. Sectors are read from here into the voice's
//                 queue, up to ~160 ms ahead of what is heard.
//   cdda        - the drive the game sees (REQ_STAT / GET_SCD position, the
//                 end of the track, the repeat count, the drive status). It
//                 only moves by what the voice has actually PLAYED, so what
//                 the game reads matches what is heard, and a game that waits
//                 for the track to end before starting the next one does not
//                 cut its last ~160 ms.
// Both start from the same state and step with the same cdda_advance(), so
// they walk the same sectors. Anything ELSE that changes `cdda` -- a play, a
// pause, a seek, a data read, a disc change -- is caught by comparing it with
// what the last sync left (s_cdda_seen): the read head restarts from the new
// state and the caller throws away the queued audio. No command handler had
// to change for that.
// ---------------------------------------------------------------------------
static cdda_state s_cdda_head;
static cdda_state s_cdda_seen;
static bool       s_cdda_rt_live = false;

static bool cdda_same(const cdda_state& a, const cdda_state& b)
{
	return a.playing == b.playing && a.status == b.status && a.repeats == b.repeats &&
	       a.CurrAddr.FAD == b.CurrAddr.FAD && a.EndAddr.FAD == b.EndAddr.FAD &&
	       a.StartAddr.FAD == b.StartAddr.FAD;
}

// Moves the drive the game sees on by the `played` sectors the voice consumed
// since the last call. Returns true instead -- the queued audio no longer
// follows the drive and must be dropped -- on the first call after a reset or
// when the game changed the drive state since the last call; the read head
// then restarts from the drive.
bool gdrom_cdda_rt_sync(u32 played)
{
	if (!s_cdda_rt_live || !cdda_same(cdda, s_cdda_seen))
	{
		s_cdda_head    = cdda;
		s_cdda_seen    = cdda;
		s_cdda_rt_live = true;
		return true;
	}
	while (played != 0 && cdda.playing)
	{
		cdda_advance(cdda, true);
		played--;
	}
	s_cdda_seen = cdda;
	return false;
}

// The next sector at the read head: true and its 2352 bytes of Red Book audio
// (little-endian) while the head plays, false and silence once it does not.
bool gdrom_cdda_rt_read(s16* sector)
{
	if (s_cdda_head.playing)
	{
		libGDR_ReadSector((u8*)sector, s_cdda_head.CurrAddr.FAD, 1, 2352);
		cdda_advance(s_cdda_head, false);
		return true;
	}
	memset(sector, 0, 2352);
	return false;
}

// The voice was (re)started or left: the next sync restarts the read head.
void gdrom_cdda_rt_reset()
{
	s_cdda_rt_live = false;
}
void gd_spi_pio_end(u8* buffer,u32 len,gd_states next_state=gds_pio_end);
void gd_process_spi_cmd();
void gd_process_ata_cmd();
void FillReadBuffer()
{
	read_buff.cache_index=0;
	u32 count = read_params.remaining_sectors;
	if (count>32)
		count=32;

	read_buff.cache_size=count*read_params.sector_type;

	libGDR_ReadSector(read_buff.cache,read_params.start_sector,count,read_params.sector_type);
	read_params.start_sector+=count;
	read_params.remaining_sectors-=count;
}

void gd_set_state(gd_states state)
{
	gd_states prev=gd_state;
	gd_state=state;
	switch(state)
	{
		case gds_waitcmd:
			GDStatus.DRDY=1;	//Can accept ata cmd :)
			GDStatus.BSY=0;		//Does not access command block
			break;

		case gds_procata:
			//verify(prev==gds_waitcmd);	//validate the previus cmd ;)

			GDStatus.DRDY=0;	//can't accept ata cmd
			GDStatus.BSY=1;		//accessing command block to process cmd
			gd_process_ata_cmd();
			break;

		case gds_waitpacket:
			verify(prev==gds_procata);	//validate the previus cmd ;)

			//prepare for packet cmd
			packet_cmd.index=0;

			//Set CoD, clear BSY and IO
			IntReason.CoD=1;
			GDStatus.BSY = 0;
			IntReason.IO=0;

			//Make DRQ valid
			GDStatus.DRQ = 1;

			//ATA can optionaly raise the interrupt ...
			//RaiseInterrupt(holly_GDROM_CMD);
			break;

		case gds_procpacket:
			verify(prev==gds_waitpacket);	//validate the previus state ;)

			GDStatus.DRQ=0;		//can't accept ata cmd
			GDStatus.BSY=1;		//accessing command block to process cmd
			gd_process_spi_cmd();
			break;
			//yep , get/set are the same !
		case gds_pio_get_data:
		case gds_pio_send_data:
			//	When preparations are complete, the following steps are carried out at the device.
			//(1)	Number of bytes to be read is set in "Byte Count" register.
			ByteCount.Set((u16)(pio_buff.size<<1));
			//(2)	IO bit is set and CoD bit is cleared.
			IntReason.IO=1;
			IntReason.CoD=0;
			//(3)	DRQ bit is set, BSY bit is cleared.
			GDStatus.DRQ=1;
			GDStatus.BSY=0;
			//(4)	INTRQ is set, and a host interrupt is issued.
			asic_RaiseInterrupt(holly_GDROM_CMD);
			/*
			The number of bytes normally is the byte number in the register at the time of receiving
			the command, but it may also be the total of several devices handled by the buffer at that point.
			*/
			break;

		case gds_readsector_pio:
			{
				/*
				If more data are to be sent, the device sets the BSY bit and repeats the above sequence
				from step 7.
				*/
				GDStatus.BSY=1;

				u32 sector_count = read_params.remaining_sectors;
				gd_states next_state=gds_pio_end;

				if (sector_count>27)
				{
					sector_count=27;
					next_state=gds_readsector_pio;
				}
				libGDR_ReadSector((u8*)&pio_buff.data[0],read_params.start_sector,sector_count,
											read_params.sector_type);
				read_params.start_sector+=sector_count;
				read_params.remaining_sectors-=sector_count;

				gd_spi_pio_end(0,sector_count*read_params.sector_type,next_state);
			}
			break;

		case gds_readsector_dma:
			FillReadBuffer();
			break;

		case gds_pio_end:

			GDStatus.DRQ=0;//all data is sent !

			gd_set_state(gds_procpacketdone);
			break;

		case gds_procpacketdone:
			/*
			7.	When the device is ready to send the status, it writes the
			final status (IO, CoD, DRDY set, BSY, DRQ cleared) to the "Status" register before making INTRQ valid.
			After checking INTRQ, the host reads the "Status" register to check the completion status.
			*/
			//Set IO, CoD, DRDY
			GDStatus.DRDY=1;
			IntReason.CoD=1;
			IntReason.IO=1;

			//Clear DRQ,BSY
			GDStatus.DRQ=0;
			GDStatus.BSY=0;
			//Make INTRQ valid
			asic_RaiseInterrupt(holly_GDROM_CMD);

			//command finished !
			gd_set_state(gds_waitcmd);
			break;

		case gds_process_set_mode:
			// GDROM_HANG_FIX (flycastPS3 P48): gd_data_0x11 is a BYTE table now
			// (gdrom_response.cpp) and REQ_MODE reads it at the byte offset; the
			// *2 dates from when it was u16[], and wrote the mode bytes elsewhere.
			if (get_gdrom_hang_fix_preset())
				memcpy(&gd_data_0x11[set_mode_offset],pio_buff.data ,pio_buff.size<<1);
			else
				memcpy(&gd_data_0x11[set_mode_offset*2],pio_buff.data ,pio_buff.size<<1);
			//end pio transfer ;)
			gd_set_state(gds_pio_end);
			break;
		default :
			die("Unhandled gdrom state ...");
			break;
	}
}


// GDROM_SPINUP (wii/main.cpp; flycastPS3 other_fix.md 3.6): a real drive with no
// disc reports BUSY while it spins up after a reset, then NODISC. The BIOS plays
// its swirl intro only if its first drive check sees a status below 6 (BUSY is
// 0, NODISC 7), so with NODISC straight away it skips the intro.
extern "C" int get_gdrom_spinup_preset();
#define GD_SPINUP_SECONDS 3
static s64 s_gd_spinup_cycles = 0;

static void gdrom_spinup_tick(u32 cycles)
{
	if (s_gd_spinup_cycles <= 0)
		return;
	s_gd_spinup_cycles -= cycles;
	if (s_gd_spinup_cycles <= 0 && gd_disk_type == NoDisk && SecNumber.Status == GD_BUSY)
		SecNumber.Status = GD_NODISC;
}

void gd_setdisc()
{
	// CDDA_STATE_FIX (Flycast): a disc change or drive reset stops the audio.
	if (get_cdda_state_fix_preset())
	{
		cdda.status = CDDA_NOINFO;
		cdda.playing = false;
	}

	gd_disk_type = (DiscType)libGDR_GetDiscType();

	switch(gd_disk_type)
	{
	case NoDisk:
		// GDROM_SPINUP: still spinning up after a reset -> BUSY, see gdrom_reg_Reset().
		SecNumber.Status = (get_gdrom_spinup_preset() && s_gd_spinup_cycles > 0) ? GD_BUSY : GD_NODISC;
		//GDStatus.BSY=0;
		//GDStatus.DRDY=1;
		break;
	case Open:
		SecNumber.Status = GD_OPEN;
		//GDStatus.BSY=0;
		//GDStatus.DRDY=1;
		break;
	case Busy:
		SecNumber.Status = GD_BUSY;
		//GDStatus.BSY=1;
		//GDStatus.DRDY=0;
		break;
	default :
		// Always set PAUSE (disc spinning, ready to read) for any disc type.
		// The BIOS boot path requires PAUSE status (0x03) to issue SPI_CD_READ.
		// STANDBY (0x02) causes the BIOS to loop indefinitely without booting.
		SecNumber.Status = GD_PAUSE;
		//GDStatus.BSY=0;
		//GDStatus.DRDY=1;
		break;
	}

	SecNumber.DiscFormat=gd_disk_type>>4;
}
void gd_reset()
{
	//Reset the drive
	gd_setdisc();
	gd_set_state(gds_waitcmd);
}
u32 GetFAD(u8* data,bool msf)
{
	if( msf )
	{
		if (get_debug_gdrom()) printf("GDROM: MSF FORMAT\n");
		return ((data[0]*60*75) + (data[1]*75) + (data[2]));
	}
	else
	{
		return (data[0]<<16) | (data[1]<<8) | (data[2]);
	}
}
//disk changes ect
void NotifyEvent_gdrom(u32 info,void* param)
{
	if (info == DiskChange)
		gd_setdisc();
}

//This handles the work of setting up the pio regs/state :)
void gd_spi_pio_end(u8* buffer,u32 len,gd_states next_state)
{
	verify(len<0xFFFF);
	pio_buff.index=0;
	pio_buff.size=len>>1;
	pio_buff.next_state=next_state;
	if (buffer!=0)
		memcpy(pio_buff.data,buffer,len);
	if (len==0)
		gd_set_state(next_state);
	else
		gd_set_state(gds_pio_send_data);
}
void gd_spi_pio_read_end(u32 len,gd_states next_state)
{
	verify(len<0xFFFF);
	pio_buff.index=0;
	pio_buff.size=len>>1;
	pio_buff.next_state=next_state;
	if (len==0)
		gd_set_state(next_state);
	else
		gd_set_state(gds_pio_get_data);
}
void gd_process_ata_cmd()
{
	//Any ata cmd clears these bits , unless aborted/error :p
	Error.ABRT=0;
	GDStatus.CHECK=0;

	switch(ata_cmd.command)
	{
	case ATA_NOP:
		printf_ata("ATA_NOP\n");
		/*
			Setting "abort" in the error register
			Setting an error in the status register
			Clearing "busy" in the status register
			Asserting the INTRQ signal
		*/

		Error.ABRT=1;
		//Error.Sense=0x00; //fixme ?
		GDStatus.BSY=0;
		GDStatus.CHECK=1;

		asic_RaiseInterrupt(holly_GDROM_CMD);
		gd_set_state(gds_waitcmd);
		break;

	case ATA_SOFT_RESET:
		{
			printf_ata("ATA_SOFT_RESET\n");
			//DRV -> preserved -> wtf is it anyway ?
			gd_reset();
		}
		break;

	case ATA_EXEC_DIAG:
		printf_ata("ATA_EXEC_DIAG\n");
		if (get_gdrom_hang_fix_preset())
		{
			// GDROM_HANG_FIX (Flycast): report "no error" and complete. Doing
			// nothing left BSY set and raised no interrupt: the caller waits forever.
			Error.full = 1;
			GDStatus.BSY = 0;
			GDStatus.CHECK = 1;
			asic_RaiseInterrupt(holly_GDROM_CMD);
			gd_set_state(gds_waitcmd);
			break;
		}
		if (get_debug_gdrom()) printf("ATA_EXEC_DIAG -- not implemented\n");
		break;

	case ATA_SPI_PACKET:
		printf_ata("ATA_SPI_PACKET\n");
		gd_set_state(gds_waitpacket);
		break;

	// Claude Test for Rez Fix - confirmed unrelated to Rez (never issued: the
	// game never sends 0xA1), but a genuine hardware-accuracy fix, kept.
	//
	// ATA IDENTIFY PACKET DEVICE (0xA1) — returns the drive identification
	// block over PIO.
	//
	// This was a silent no-op: no data, no state change, and crucially no
	// completion interrupt, so a host that issues 0xA1 and waits for the
	// transfer to finish waits forever. Unlike die() it does not hang the
	// emulator, so everything else keeps running while the guest spins —
	// exactly the observed failure mode. Ported from the NullDC PSP port.
	case ATA_IDENTIFY_DEV:
		printf_ata("ATA_IDENTIFY_DEV\n");
		GDStatus.BSY = 0;
		// GDROM_HANG_FIX (Flycast): an ATA command has no SPI packet; offset and
		// length came from whatever the LAST packet left in packet_cmd (and could
		// run past the 80-byte table). Send the whole block.
		if (get_gdrom_hang_fix_preset())
			gd_spi_pio_end(&reply_a1[0], 0x50);
		else
			gd_spi_pio_end(&reply_a1[packet_cmd.data_8[2] & ~1], packet_cmd.data_8[4]);
		break;

	// Claude Test for Rez Fix - confirmed unrelated to Rez (never issued: the
	// game never sends 0xEC), but a genuine hardware-accuracy fix, kept.
	//
	// ATA IDENTIFY DEVICE (0xEC) on an ATAPI device must NOT return an ATA
	// identify block: it aborts and leaves the ATAPI signature in the task-file
	// registers (SecCount=1, SecNumber=1, ByteCount=0xEB14) with ABRT+CHECK set.
	// That signature is exactly how a driver tells "packet device" from "plain
	// ATA disk", and the completion interrupt is what releases the caller.
	//
	// This case did not exist at all — 0xEC fell through to the `default:`
	// branch, which is die(). Ported from the NullDC PSP port, which boots Rez.
	case ATA_IDENTIFY:
		printf_ata("ATA_IDENTIFY\n");
		// Set the ATAPI signature
		DriveSel &= 0xf0;

		SecCount.full  = 1;
		SecNumber.full = 1;
		ByteCount.low  = 0x14;
		ByteCount.hi   = 0xeb;

		// Command aborted — this is the correct ATAPI response to 0xEC
		Error.full = 0x4;

		GDStatus.full  = 0;
		GDStatus.DRDY  = 1;
		GDStatus.CHECK = 1;

		asic_RaiseInterrupt(holly_GDROM_CMD);
		gd_set_state(gds_waitcmd);
		break;

	case ATA_SET_FEATURES:
		printf_ata("ATA_SET_FEATURES\n");

		//Set features sets :
		//Error : ABRT
		Error.ABRT=0;	//command was not aborted ;) [hopefully ...]

		//status : DRDY , DSC , DF , CHECK
		//DRDY is set on state change
		GDStatus.DSC=0;
		GDStatus.DF=0;
		GDStatus.CHECK=0;
		asic_RaiseInterrupt(holly_GDROM_CMD);  //???
		gd_set_state(gds_waitcmd);
		break;

	default:
		if (get_gdrom_hang_fix_preset())
		{
			// GDROM_HANG_FIX (Flycast): abort it like a real drive -- ABRT, sense
			// key 5 (illegal request), CHECK, completion IRQ. die() hangs the Wii.
			printf("GDROM: unknown ATA command %02X, aborted\n", ata_cmd.command);
			Error.ABRT = 1;
			Error.Sense = 5;
			GDStatus.BSY = 0;
			GDStatus.CHECK = 1;
			asic_RaiseInterrupt(holly_GDROM_CMD);
			gd_set_state(gds_waitcmd);
			break;
		}
		die("Unkown ATA command..");
		break;
	};
}

void gd_process_spi_cmd()
{
	printf_spi("SPI cmd %02x;",packet_cmd.data_8[0]);
	printf_spi("params: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x \n",
		packet_cmd.data_8[0], packet_cmd.data_8[1], packet_cmd.data_8[2], packet_cmd.data_8[3], packet_cmd.data_8[4], packet_cmd.data_8[5],
		packet_cmd.data_8[6], packet_cmd.data_8[7], packet_cmd.data_8[8], packet_cmd.data_8[9], packet_cmd.data_8[10], packet_cmd.data_8[11] );

	GDStatus.CHECK=0;

	switch(packet_cmd.data_8[0])
	{
	case SPI_TEST_UNIT	:
    if(get_debug_loop() == 1){
		  printf_spicmd("SPI_TEST_UNIT\n");
    }

		GDStatus.CHECK=SecNumber.Status==GD_BUSY;	//drive is ready ;)

		gd_set_state(gds_procpacketdone);
		break;

	case SPI_REQ_MODE:
		printf_spicmd("SPI_REQ_MODE\n");
		gd_spi_pio_end((u8*)&gd_data_0x11[packet_cmd.data_8[2]&~1],packet_cmd.data_8[4]);
		break;

		/////////////////////////////////////////////////
		// *FIXME* CHECK FOR DMA, Diff Settings !?!@$#!@%
	// Claude Test for Rez Fix - confirmed unrelated to Rez (this game's reads
	// never hit the sector_type=2340 branch), but a genuine hardware-accuracy
	// fix (real per-flag sector sizing instead of a hardcoded 2048), kept.
	case SPI_CD_READ:
	case SPI_CD_READ2:
		{
#define readcmd packet_cmd.GDReadBlock

			// Sector size is selected by the data-select flags, NOT fixed at
			// 2048. head+subh+data with expdtype==3 is the raw-ish read (header
			// + subheader + user data = 2340 bytes) that Mode2/CDI content uses.
			// Hardcoding 2048 here hands the game correctly-sized-looking but
			// wrongly-framed data: the read "succeeds", the game gets garbage
			// and quietly stops submitting geometry. (Ported from the NullDC PSP
			// port, which boots Rez.)
			u32 sector_type=2048;
			if (readcmd.head==1 && readcmd.subh==1 && readcmd.data==1 &&
			    readcmd.expdtype==3 && readcmd.other==0)
			{
				sector_type=2340;
			}
			else if (get_debug_gdrom() && (readcmd.head || readcmd.subh || readcmd.other || (!readcmd.data)))
			{
				printf("GDROM: unsupported CD_READ flags head=%u subh=%u data=%u "
				       "other=%u expdtype=%u - falling back to 2048-byte sectors\n",
				       (u32)readcmd.head, (u32)readcmd.subh, (u32)readcmd.data,
				       (u32)readcmd.other, (u32)readcmd.expdtype);
			}

			u32 start_sector = GetFAD(&readcmd.b[2],readcmd.prmtype);

			u32 sector_count = (readcmd.b[8]<<16) | (readcmd.b[9]<<8) | (readcmd.b[10]);
			// GDROM_HANG_FIX (Flycast): CD_READ2 carries its length in bytes 6-7.
			if (get_gdrom_hang_fix_preset() && packet_cmd.data_8[0] == SPI_CD_READ2)
				sector_count = (readcmd.b[6]<<8) | readcmd.b[7];

			// GDROM_STAT_FIX: a data read; REQ_STAT/GET_SCD report it from now on.
			s_cdda_pos_valid = false;

			// CDDA_STATE_FIX (Flycast SPI_CD_READ): the drive cannot play audio
			// and read data at once -- a data read ends the CD-DA. The legacy
			// code kept mixing audio sectors in while the game loaded.
			if (get_cdda_state_fix_preset())
			{
				if (cdda.playing)
					SecNumber.Status = GD_PAUSE;
				cdda.playing = false;
				cdda.status = CDDA_NOINFO;
			}

			read_params.start_sector=start_sector;
			read_params.remaining_sectors=sector_count;
			read_params.sector_type = sector_type;//yeah i know , not realy many types supported ...
      if (get_debug_gdrom() && get_debug_loop()) {
			  printf_spicmd("SPI_CD_READ sec=%d sz=%d/%d dma=%d\n",read_params.start_sector,read_params.remaining_sectors,read_params.sector_type,Features.CDRead.DMA);
      }
			if (get_debug_gdrom()) printf("[GDR] SPI_CD_READ: FAD=%d count=%d secsz=%d dma=%d (%d bytes)\n",
				read_params.start_sector,read_params.remaining_sectors,read_params.sector_type,
				Features.CDRead.DMA,read_params.remaining_sectors*read_params.sector_type);
			if (Features.CDRead.DMA==1)
			{
				gd_set_state(gds_readsector_dma);
			}
			else
			{
				gd_set_state(gds_readsector_pio);
			}
		}
		break;

	case SPI_GET_TOC:
		{
			printf_spicmd("SPI_GET_TOC\n");
			//printf("SPI_GET_TOC - %d\n",(packet_cmd.data_8[4]) | (packet_cmd.data_8[3]<<8) );
			u32 toc_gd[102];

			//toc - dd/sd
			libGDR_GetToc(&toc_gd[0],packet_cmd.data_8[1]&0x1);

			u32 toc_len = (packet_cmd.data_8[4]) | (packet_cmd.data_8[3]<<8);
			// GDROM_HANG_FIX (Flycast): the request can ask for up to 64K, but the
			// TOC is 408 bytes -- send no more than exists (a longer length read
			// past toc_gd on the stack, and 0xFFFF tripped gd_spi_pio_end's verify).
			if (get_gdrom_hang_fix_preset() && toc_len > sizeof(toc_gd))
				toc_len = sizeof(toc_gd);
			gd_spi_pio_end((u8*)&toc_gd[0], toc_len);
		}
		break;

		//mount/map drive ? some kind of reset/unlock ??
		//seems like a non data command :)
	case 0x70:
		printf_spicmd("SPI : unkown ? [0x70]\n");
		/*GDStatus.full=0x50; //FIXME
		RaiseInterrupt(holly_GDROM_CMD);*/

		gd_set_state(gds_procpacketdone);
		break;
	case 0x71:
		{
			printf_spicmd("SPI : unkown ? [0x71]\n");
			if (get_debug_gdrom()) printf("SPI : unkown ? [0x71]\n");

			gd_spi_pio_end((u8*)&gd_data_0x71[0],gd_data_0x71_len);//uCount

			// GDROM_071_STATUS (experimental, default off): PSP sets the drive
			// status after the 0x71 reply; we did not. 0x71 is a Sega vendor
			// command Rez issues during its disc-streaming setup, then reads
			// SecNumber.Status back to gate its loader state machine.
			//   on  (063ba06 / PSP): GdRom/CdRom_XA -> PAUSE, else STANDBY.
			//   off (legacy, and the Hyper Street Fighter 2 working baseline):
			//       leave the status exactly as it was before this command.
			if (get_gdrom_071_status_preset())
				SecNumber.Status = ((gd_disk_type == GdRom) || (gd_disk_type == CdRom_XA))
				                 ? GD_PAUSE : GD_STANDBY;
		}
		break;
	case SPI_SET_MODE:
		{
			printf_spicmd("SPI_SET_MODE\n");
			u32 Offset = packet_cmd.data_8[2];
			u32 Count = packet_cmd.data_8[4];
			// GDROM_HANG_FIX (Flycast): clip to the 10 writable bytes instead of a
			// verify() that hangs the Wii on a bad request.
			if (get_gdrom_hang_fix_preset())
				Count = Offset < 10 ? (Count < 10 - Offset ? Count : 10 - Offset) : 0;
			verify((Offset+Count)<11);	//cant set write olny things :P
			set_mode_offset=Offset;
			gd_spi_pio_read_end(Count,gds_process_set_mode);
		}

		break;

	// SPI_CD_READ2 is now handled together with SPI_CD_READ above (as in the
	// PSP port). It used to land here and complete as a no-op, which returns
	// no data at all for what is a real read request.

	case SPI_REQ_STAT:
		{
			printf_spicmd("SPI_REQ_STAT\n");
			if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: SPI_REQ_STAT\n");
			u8 stat[10];

			//0	0	0	0	0	STATUS
			stat[0]=SecNumber.Status;	//low nibble
			//1	Disc Format	Repeat Count
			stat[1]=(u8)(SecNumber.DiscFormat<<4) | (cdda.repeats);
			//2	Address	Control
			stat[2]=0x4;
			//3	TNO
			stat[3]=1;  // Track 1 (data track)
			//4	X
			stat[4]=0;
			//5	FAD
			stat[5]=cdda.CurrAddr.B0;
			//6	FAD
			stat[6]=cdda.CurrAddr.B1;
			//7	FAD
			stat[7]=cdda.CurrAddr.B2;

			if (get_gdrom_stat_fix_preset())
			{
				// GDROM_STAT_FIX (Flycast SPI_REQ_STAT, flycastPS3 3.3a): the B0..B2
				// bytes above are bits 31-8 on big endian -- FAD 45150 read back as
				// 176. Shift the FAD itself, and take the track and ctrl/ADR from the
				// TOC instead of a fixed "track 1, 0x04".
				const u32 fad = gd_report_fad();
				u32 tstart;
				u8  ctrl_adr;
				const u32 track = libGDR_GetTrackForFAD(fad, &tstart, &ctrl_adr);
				stat[2]=ctrl_adr;
				stat[3]=(u8)track;
				stat[4]=1;                 // index
				stat[5]=(u8)(fad>>16);
				stat[6]=(u8)(fad>>8);
				stat[7]=(u8)fad;
			}
			//8	Max Read Error Retry Times
			stat[8]=0;
			//9	0	0	0	0	0	0	0	0
			stat[9]=0;


			verify((packet_cmd.data_8[2]+packet_cmd.data_8[4])<11);
			gd_spi_pio_end(&stat[packet_cmd.data_8[2]],packet_cmd.data_8[4]);
		}
		break;

	case SPI_REQ_ERROR:
		printf_spicmd("SPI_REQ_ERROR\n");
		if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: SPI_REQ_ERROR\n");

		u8 resp[10];
		resp[0]=0xF0;
		resp[1]=0;
		resp[2]= SecNumber.Status==GD_BUSY ? 2:0;//sense
		resp[3]=0;
		resp[4]=resp[5]=resp[6]=resp[7]=0; //Command Specific Information
		resp[8]=0;//Additional Sense Code
		resp[9]=0;//Additional Sense Code Qualifier

		gd_spi_pio_end(resp,packet_cmd.data_8[4]);
		break;

	case SPI_REQ_SES:
		printf_spicmd("SPI_REQ_SES\n");

		u8 ses_inf[6];
		libGDR_GetSessionInfo(ses_inf,packet_cmd.data_8[2]);
		ses_inf[0]=SecNumber.Status;
		if (get_debug_gdrom()) {
			printf("[GDR] SPI_REQ_SES: ses=%u status=0x%02X disc_fmt=%u cnt=%u resp=[%02X %02X %02X %02X %02X %02X]\n",
			       (unsigned int)packet_cmd.data_8[2], (unsigned int)SecNumber.Status, (unsigned int)SecNumber.DiscFormat,
			       (unsigned int)ses_inf[3],
			       (unsigned int)ses_inf[0],(unsigned int)ses_inf[1],(unsigned int)ses_inf[2],
			       (unsigned int)ses_inf[3],(unsigned int)ses_inf[4],(unsigned int)ses_inf[5]);
		}
		gd_spi_pio_end((u8*)&ses_inf[0], 6);  // always send full 6-byte session response
		break;

	case SPI_CD_OPEN:
		printf_spicmd("SPI_CD_OPEN\n");
		if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: SPI_CD_OPEN\n");


		gd_set_state(gds_procpacketdone);
		break;

	case SPI_CD_PLAY:
		{
			printf_spicmd("SPI_CD_PLAY\n");
			if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: SPI_CD_PLAY\n");
			//cdda.CurrAddr.FAD=60000;

			if (get_cdda_state_fix_preset())
			{
				// CDDA_STATE_FIX (Flycast SPI_CD_PLAY). The legacy code below plays
				// whatever the state, and reads the repeat count on a resume too.
				const u32 ptype = packet_cmd.data_8[1] & 7;
				if (ptype == 1 || ptype == 2)
				{
					const bool msf = ptype == 2;
					cdda.CurrAddr.FAD = cdda.StartAddr.FAD = GetFAD(&packet_cmd.data_8[2], msf);
					cdda.EndAddr.FAD = GetFAD(&packet_cmd.data_8[8], msf);
					if (cdda.EndAddr.FAD == 0)
					{
						// End 0 = the last sector of the disc.
						u8 ses_inf[6] = { 0 };
						libGDR_GetSessionInfo(ses_inf, 0);
						cdda.EndAddr.FAD = (ses_inf[3] << 16) | (ses_inf[4] << 8) | ses_inf[5];
					}
					cdda.repeats = packet_cmd.data_8[6] & 0xF;
					cdda.status = CDDA_PLAYING;
					cdda.playing = true;
					SecNumber.Status = GD_PLAY;
					GDStatus.DSC = 1;
					s_cdda_pos_valid = true;
				}
				else if (ptype == 7)
				{
					// Resume only a PAUSED play, unless it already ran past its end.
					if (cdda.status == CDDA_PAUSED)
					{
						if (cdda.CurrAddr.FAD > cdda.EndAddr.FAD)
						{
							cdda.status = CDDA_TERMINATED;
							cdda.playing = false;
							SecNumber.Status = GD_STANDBY;
						}
						else
						{
							cdda.status = CDDA_PLAYING;
							cdda.playing = true;
							SecNumber.Status = GD_PLAY;
						}
					}
				}
				else
				{
					die("SPI_CD_PLAY: unknown parameter");
				}
				gd_set_state(gds_procpacketdone);
				break;
			}

			cdda.playing=true;
			SecNumber.Status=GD_PLAY;
			s_cdda_pos_valid=true;   // GDROM_STAT_FIX: report the CD-DA head

			u32 param_type=packet_cmd.data_8[1]&0x7;
			if (get_debug_gdrom()) printf("param_type=%d\n",param_type);
			if (param_type==1)
			{
				cdda.StartAddr.FAD=cdda.CurrAddr.FAD=GetFAD(&packet_cmd.data_8[2],0);
				cdda.EndAddr.FAD=GetFAD(&packet_cmd.data_8[8],0);
				GDStatus.DSC=1;	//we did the seek xD lol
			}
			else if (param_type==2)
			{
				cdda.StartAddr.FAD=cdda.CurrAddr.FAD=GetFAD(&packet_cmd.data_8[2],1);
				cdda.EndAddr.FAD=GetFAD(&packet_cmd.data_8[8],1);
				GDStatus.DSC=1;	//we did the seek xD lol
			}
			else if (param_type==7)
			{
				//Resume from previus pos :)
			}
			else
			{
				die("SPI_CD_SEEK  : not known parameter..");
			}
			cdda.repeats=packet_cmd.data_8[6]&0xF;
			if (get_debug_gdrom()) printf("cdda.StartAddr=%d\n",cdda.StartAddr.FAD);
			if (get_debug_gdrom()) printf("cdda.EndAddr=%d\n",cdda.EndAddr.FAD);
			if (get_debug_gdrom()) printf("cdda.repeats=%d\n",cdda.repeats);
			if (get_debug_gdrom()) printf("cdda.playing=%d\n",cdda.playing);
			if (get_debug_gdrom()) printf("cdda.CurrAddr=%d\n",cdda.CurrAddr.FAD);

			gd_set_state(gds_procpacketdone);
		}
		break;

	case SPI_CD_SEEK:
		{
			printf_spicmd("SPI_CD_SEEK\n");
			if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: SPI_CD_SEEK\n");

			SecNumber.Status=GD_PAUSE;
			// CDDA_STATE_FIX (Flycast): a seek pauses a playing CD-DA (a later
			// CD_PLAY 7 resumes it); any other state is left as it was.
			const bool state_fix = get_cdda_state_fix_preset() != 0;
			if (state_fix && cdda.status == CDDA_PLAYING)
				cdda.status = CDDA_PAUSED;
			cdda.playing=false;

			u32 param_type=packet_cmd.data_8[1]&0x7;
			if (get_debug_gdrom()) printf("param_type=%d\n",param_type);
			if (param_type==1)
			{
				cdda.StartAddr.FAD=cdda.CurrAddr.FAD=GetFAD(&packet_cmd.data_8[2],0);
				GDStatus.DSC=1;	//we did the seek xD lol
			}
			else if (param_type==2)
			{
				cdda.StartAddr.FAD=cdda.CurrAddr.FAD=GetFAD(&packet_cmd.data_8[2],1);
				GDStatus.DSC=1;	//we did the seek xD lol
			}
			else if (param_type==3)
			{
				//stop audio , goto home
				SecNumber.Status=GD_STANDBY;
				cdda.StartAddr.FAD=cdda.CurrAddr.FAD=150;
				if (state_fix)
					cdda.status=CDDA_NOINFO;
				GDStatus.DSC=1;	//we did the seek xD lol
			}
			else if (param_type==4)
			{
				if (get_cdda_pause_fix_preset())
				{
					// CDDA_PAUSE_FIX: pause only (nullDC-v1, Reicast, Flycast, and
					// this file before Feb 2026). The common code above already set
					// GD_PAUSE and stopped playback; the position stays, so a
					// CD_PLAY param 7 resumes from here. Fixed ChuChu Rocket and
					// Looney Tunes music stopping after a pause (flycastPS3 1.2).
				}
				else
				{
					//pause audio/stop - drive goes to STANDBY, positioned at FAD 150
					cdda.CurrAddr.FAD = cdda.StartAddr.FAD = 150;
					cdda.playing = 0;
					SecNumber.Status = GD_STANDBY;  // STANDBY = audio playback ended/stopped
					GDStatus.DSC=1;
					if (state_fix)
						cdda.status = CDDA_NOINFO;   // this legacy "pause" is a stop
				}
			}
			else
			{
				die("SPI_CD_SEEK  : not known parameter..");
			}

			if (get_debug_gdrom()) printf("cdda.StartAddr=%d\n",cdda.StartAddr.FAD);
			if (get_debug_gdrom()) printf("cdda.EndAddr=%d\n",cdda.EndAddr.FAD);
			if (get_debug_gdrom()) printf("cdda.repeats=%d\n",cdda.repeats);
			if (get_debug_gdrom()) printf("cdda.playing=%d\n",cdda.playing);
			if (get_debug_gdrom()) printf("cdda.CurrAddr=%d\n",cdda.CurrAddr.FAD);
			if (get_debug_gdrom()) printf("[GDR] SPI_CD_SEEK done: Status=0x%02X (%s) DSC=%d\n",SecNumber.Status,SecNumber.Status==GD_STANDBY?"STANDBY":SecNumber.Status==GD_PAUSE?"PAUSE":SecNumber.Status==GD_PLAY?"PLAY":"?",GDStatus.DSC);


			gd_set_state(gds_procpacketdone);
		}
		break;

	case SPI_CD_SCAN:
		printf_spicmd("SPI_CD_SCAN\n");
		if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: SPI_CD_SCAN\n");


		gd_set_state(gds_procpacketdone);
		break;

	case SPI_GET_SCD:
		{
			u32 format;
			format=packet_cmd.data_8[1]&0xF;
			u32 alloc_len = (packet_cmd.data_8[3]<<8)|packet_cmd.data_8[4];
			if (get_debug_loop()) printf("[GDR] SPI_GET_SCD fmt=%u alloc=%u status=0x%02X subc_info[1] will be 0x%02X\n",
				format, alloc_len, (u32)SecNumber.Status,
				(SecNumber.Status==GD_STANDBY)?0x13:(SecNumber.Status==GD_PAUSE)?0x15:(SecNumber.Status==GD_PLAY)?0x11:(cdda.playing?0x11:0x15));
			u32 sz;
			u8 subc_info[100];
		memset(subc_info, 0, 100);  // zero all; BIOS requests 100 bytes, we fill 18, rest must be 0


			//0	Reserved
			subc_info[0]=0;
			//1	Audio status
			if (SecNumber.Status==GD_STANDBY)
			{
				//13h	Audio playback ended normally
				subc_info[1]=0x13;
			}
			else if (SecNumber.Status==GD_PAUSE)
			{
				// 0x15 = No audio status (data disc, not playing audio, ready to read)
				subc_info[1]=0x15;
			}
			else if (SecNumber.Status==GD_PLAY)
			{
				//11h	Audio playback in progress
				subc_info[1]=0x11;
			}
			else
			{
				if (cdda.playing)
					subc_info[1]=0x11;//11h	Audio playback in progress
				else
					subc_info[1]=0x15;//15h	No audio status information
			}

			// CDDA_STATE_FIX (Flycast gd_get_subcode): the audio status comes from
			// the CD-DA state, not the drive status -- a paused play reads 12h
			// (the code above said 15h "no information" for it).
			if (get_cdda_state_fix_preset())
			{
				switch (cdda.status)
				{
				case CDDA_PLAYING:    subc_info[1]=0x11; break;	// playback in progress
				case CDDA_PAUSED:     subc_info[1]=0x12; break;	// playback paused
				case CDDA_TERMINATED: subc_info[1]=0x13; break;	// playback ended normally
				default:              subc_info[1]=0x15; break;	// no audio status information
				}
			}

			if (format==0)
			{
				// Format 0: Current Position Data (Sega SPI spec)
				// Response: 4-byte header + 14 bytes position data (total 18 bytes)
				// Times are BCD-encoded MSF (minutes, seconds, frames at 75fps)
				u32 absFAD = cdda.CurrAddr.FAD ? cdda.CurrAddr.FAD : 150;
				u32 relFAD = (absFAD >= 150) ? (absFAD - 150) : 0;
				// Convert to MSF (BCD)
				u32 absFrames = absFAD % 75;
				u32 absSec    = (absFAD / 75) % 60;
				u32 absMin    = (absFAD / 75) / 60;
				u32 relFrames = relFAD % 75;
				u32 relSec    = (relFAD / 75) % 60;
				u32 relMin    = (relFAD / 75) / 60;
				#define TOBCD(x) ((((x)/10)<<4)|((x)%10))
				subc_info[2]=0x00;
				subc_info[3]=0x0E;  // data length = 14 bytes
				subc_info[4]=0x14;  // CTRL=4 data track (low nibble), ADR=1 current position (high nibble)
				subc_info[5]=0x01;  // TNO = track 1
				subc_info[6]=0x01;  // Index = 1
				subc_info[7]=(u8)TOBCD(relMin);    // Relative Min (BCD)
				subc_info[8]=(u8)TOBCD(relSec);    // Relative Sec (BCD)
				subc_info[9]=(u8)TOBCD(relFrames); // Relative Frame (BCD)
				subc_info[10]=0x00;
				subc_info[11]=(u8)TOBCD(absMin);    // Absolute Min (BCD)
				subc_info[12]=(u8)TOBCD(absSec);    // Absolute Sec (BCD)
				subc_info[13]=(u8)TOBCD(absFrames); // Absolute Frame (BCD)
				#undef TOBCD
				sz=alloc_len;  // send exactly what BIOS requested (100 bytes); bytes 18+ are zero-padded
				// GDROM_STAT_FIX: never more than the buffer holds (alloc_len is up to 64K).
				if (get_gdrom_stat_fix_preset() && sz>sizeof(subc_info))
					sz=sizeof(subc_info);
				if (get_debug_loop()) printf("[GDR] SPI_GET_SCD fmt=0: bytes[0..13]=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X sz=%u\n",
					subc_info[0],subc_info[1],subc_info[2],subc_info[3],subc_info[4],subc_info[5],subc_info[6],
					subc_info[7],subc_info[8],subc_info[9],subc_info[10],subc_info[11],subc_info[12],subc_info[13],sz);
			}
			else
			{
				//2	DATA Length MSB (0 = 0h)
				subc_info[2]=0;
				//3	DATA Length LSB (14 = Eh)
				subc_info[3]=0xE;
				//4	Control	ADR
				subc_info[4]=0x14;	//CTRL=4(data) in low nibble, ADR=1 in high nibble
				//5-13	DATA-Q
				u8* subc=&subc_info[5];
				//-When ADR = 1
				//Byte	Description
				//0	Control	1(ADR)
					subc[0]=0x14;//Control(data track)|ADR=1
				//1	TNO
					subc[1]=1;//Track number - track 1 (data track at FAD 150)
				//2	X
				subc[2]=1;//gap #1 (main track)
				//3-5	Elapsed FAD within track
				u32 FAD_el=cdda.CurrAddr.FAD-cdda.StartAddr.FAD;
				subc[3]=(u8)(FAD_el>>16);
				subc[4]=(u8)(FAD_el>>8);
				subc[5]=(u8)(FAD_el>>0);
				//6	0	0	0	0	0	0	0	0
				subc[6]=0;//
				//7-9	???
					subc[7]=(u8)(cdda.CurrAddr.FAD>>16);  // abs FAD MSB
					subc[8]=(u8)(cdda.CurrAddr.FAD>>8);
					subc[9]=(u8)(cdda.CurrAddr.FAD>>0);  // abs FAD LSB
				//we'l see about em ;p
				if (get_debug_loop()) printf("[GDR] SPI_GET_SCD fmt=%u Status=0x%02X TNO=%u X=%u FAD_el=%u absFAD=%u\n",format,SecNumber.Status,subc[1],subc[2],FAD_el,cdda.CurrAddr.FAD);
				sz=12;

				if (get_gdrom_stat_fix_preset())
				{
					// GDROM_STAT_FIX (Flycast gd_get_subcode format 1, flycastPS3
					// 3.3b): the block above starts DATA-Q at [5] and writes 0x14 a
					// second time, so every later byte is one late, and sz=12 cuts the
					// absolute FAD. 14 bytes, Q data right after the length; track,
					// ctrl/ADR and the elapsed FADs from the TOC.
					const u32 fad = gd_report_fad();
					u32 tstart;
					u8  ctrl_adr;
					const u32 track = libGDR_GetTrackForFAD(fad, &tstart, &ctrl_adr);
					const u32 elapsed = fad - tstart;
					subc_info[2]=0;
					subc_info[3]=0xE;
					subc_info[4]=ctrl_adr;
					subc_info[5]=(u8)track;
					subc_info[6]=1;                 // index
					subc_info[7]=(u8)(elapsed>>16);
					subc_info[8]=(u8)(elapsed>>8);
					subc_info[9]=(u8)elapsed;
					subc_info[10]=0;
					subc_info[11]=(u8)(fad>>16);
					subc_info[12]=(u8)(fad>>8);
					subc_info[13]=(u8)fad;
					sz = alloc_len < 14 ? alloc_len : 14;
				}
				//printf("NON raw subcode read -- partialy wrong\n");
			}

			gd_spi_pio_end((u8*)&subc_info[0],sz);
		}
		break;

	default:
		if (get_debug_gdrom()) printf("GDROM: Unhandled Sega SPI frame: %X\n", packet_cmd.data_8[0]);

		gd_set_state(gds_procpacketdone);
		break;
	}
}
//Read handler
u32 ReadMem_gdrom(u32 Addr, u32 sz)
{
	switch (Addr)
	{
		//cancel interrupt
	case GD_STATUS_Read :
		asic_CancelInterrupt(holly_GDROM_CMD);	//Clear INTRQ signal
		printf_rm("GDROM: STATUS [cancel int](v=%X)\n",GDStatus.full);
		return GDStatus.full | (1<<4);

	case GD_ALTSTAT_Read:
		printf_rm("GDROM: Read From AltStatus (v=%X)\n",GDStatus.full);
		return GDStatus.full | (1<<4);

	case GD_BYCTLLO	:
		printf_rm("GDROM: Read From GD_BYCTLLO\n");
		return ByteCount.low;

	case GD_BYCTLHI	:
		printf_rm("GDROM: Read From GD_BYCTLHI\n");
		return ByteCount.hi;


	case GD_DATA:
		if(2!=sz)
			if (get_debug_gdrom()) printf("GDROM: Bad size on DATA REG Read\n");

		if (gd_state == gds_pio_send_data)
		{
			if (pio_buff.index==pio_buff.size)
			{ if (get_debug_gdrom()) printf("GDROM: Illegal Read From DATA (underflow)\n"); }
			else
			{
				u32 rv= HOST_TO_LE16(pio_buff.data[pio_buff.index]);
				pio_buff.index+=1;
				ByteCount.Set(ByteCount.Get()-2);
				if (pio_buff.index==pio_buff.size)
				{
					verify(pio_buff.next_state != gds_pio_send_data);
					//end of pio transfer !
					gd_set_state(pio_buff.next_state);
				}
				return rv;
			}

		}
		else
			if (get_debug_gdrom()) printf("GDROM: Illegal Read From DATA (wrong mode)\n");

		return 0;

	case GD_DRVSEL:
		printf_rm("GDROM: Read From DriveSel\n");
		return DriveSel;

	case GD_ERROR_Read:
		printf_rm("GDROM: Read from ERROR Register\n");
		return Error.full;

	case GD_IREASON_Read:
		printf_rm("GDROM: Read from INTREASON Register\n");
		return IntReason.full;

	case GD_SECTNUM:
		printf_rm("GDROM: Read from SecNumber Register (v=%X)\n", SecNumber.full);
		return SecNumber.full;

	default:
		if (get_debug_gdrom()) printf("GDROM: Unhandled Read From %X sz:%X\n",Addr,sz);
		return 0;
	}
}

//Write Handler
void WriteMem_gdrom(u32 Addr, u32 data, u32 sz)
{
	switch(Addr)
	{
	case GD_BYCTLLO:
		printf_rm("GDROM: Write to GD_BYCTLLO = %X sz:%X\n",data,sz);
		ByteCount.low =(u8) data;
		break;

	case GD_BYCTLHI:
		printf_rm("GDROM: Write to GD_BYCTLHI = %X sz:%X\n",data,sz);
		ByteCount.hi =(u8) data;
		break;

	case GD_DATA:
		{
			if(2!=sz)
				if (get_debug_gdrom()) printf("GDROM: Bad size on DATA REG\n");
			if (gd_state == gds_waitpacket)
			{
				packet_cmd.data_16[packet_cmd.index]=HOST_TO_LE16((u16)data);
				packet_cmd.index+=1;
				if (packet_cmd.index==6)
					gd_set_state(gds_procpacket);
			}
			else if (gd_state == gds_pio_get_data)
			{
				pio_buff.data[pio_buff.index]=HOST_TO_LE16((u16)data);
				pio_buff.index+=1;
				if (pio_buff.size==pio_buff.index)
				{
					verify(pio_buff.next_state!=gds_pio_get_data);
					gd_set_state(pio_buff.next_state);
				}
			}
			else
				if (get_debug_gdrom()) printf("GDROM: Illegal Write to DATA\n");
			return;
		}
	case GD_DEVCTRL_Write:
		if (get_debug_gdrom()) printf("GDROM: Write GD_DEVCTRL ( Not implemented on dc)\n");
		break;

	case GD_DRVSEL:
		if (get_debug_gdrom()) printf("GDROM: Write to GD_DRVSEL\n");
		// GDROM_HANG_FIX (Flycast): only the low 5 bits are writable.
		if (get_gdrom_hang_fix_preset())
			DriveSel = (DriveSel & 0xe0) | (data & 0x1f);
		else
			DriveSel = data;
		break;


		//	By writing "3" as Feature Number and issuing the Set Feature command,
		//	the PIO or DMA transfer mode set in the Sector Count register can be selected.
		//	The actual transfer mode is specified by the Sector Counter Register.

	case GD_FEATURES_Write:
		printf_rm("GDROM: Write to GD_FEATURES\n");
		Features.full =(u8) data;
		break;

	case GD_SECTCNT_Write:
		if (get_debug_gdrom()) printf("GDROM: Write to SecCount = %X\n", data);
		SecCount.full =(u8) data;
		break;

	case GD_SECTNUM	:
		if (get_debug_gdrom()) printf("GDROM: Write to SecNum; not possible = %X\n", data);
		break;

	case GD_COMMAND_Write:
		// GDROM_HANG_FIX (Flycast): a wrong-size write, or a command to the slave
		// drive (which does not exist), is ignored -- not a verify() hang.
		if (get_gdrom_hang_fix_preset() && (sz != 1 || (DriveSel & 0x10)))
		{
			printf("GDROM: COMMAND write ignored (size %u, drive select %02X)\n", sz, DriveSel);
			break;
		}
		verify(sz==1);
		if ((data !=ATA_NOP) && (data != ATA_SOFT_RESET))
			verify(gd_state==gds_waitcmd);
		//printf("\nGDROM:\tCOMMAND: %X !\n", data);
		ata_cmd.command=(u8)data;
		gd_set_state(gds_procata);
		break;

	default:
		if (get_debug_gdrom()) printf("\nGDROM:\tUnhandled Write to %X <= %X sz:%X\n",Addr,data,sz);
		break;
	}
}

//is this needed ?
void UpdateGDRom()
{
	if(!(SB_GDST&1) || !(SB_GDEN &1))
		return;

	// GDROM_HANG_FIX (Flycast GDRomschd): the read is fully drained, so there is
	// nothing to move. A DMA set up longer than its read stays SB_GDST=1 after
	// the packet completed below; without this guard every later call would
	// re-run that completion (procpacketdone + IRQ) on top of the next command.
	if (get_gdrom_hang_fix_preset() && read_params.remaining_sectors == 0 &&
	    read_buff.cache_size == read_buff.cache_index)
		return;

	//SB_GDST=0;

	//TODO : Fix dmaor
	u32 dmaor	= DMAC_DMAOR.full;

	// GDROM_HANG_FIX (Flycast UpdateGDRom): SB_GDLEN = 0 means 32 MB (0x02000000),
	// not "nothing" -- 0 used to raise the end IRQ at once with no data moved.
	const u32 gd_len = (get_gdrom_hang_fix_preset() && SB_GDLEN == 0) ? 0x02000000u : SB_GDLEN;

	u32	src		= SB_GDSTARD,
		len		= gd_len-SB_GDLEND ;

	// GDROM_DELAY: spend the paced byte budget instead of taking 32000 a call.
	// Only when there is something left to move -- a zero-length call still has
	// to fall through to the completion checks at the bottom.
	u32 chunk = 32000;
	if (get_gdrom_delay() > 0 && len != 0)
	{
		chunk = s_gd_budget & ~31u;	// keep the 32-byte alignment checked below
		if (chunk == 0)
			return;					// no credit yet; resume on the next SlowUpdate
		if (chunk > 32000)
			chunk = 32000;
	}
	len=min(len,chunk);
	// do we need to do this for gdrom dma ?
	if(0x8201 != (dmaor &DMAOR_MASK)) {
		if (get_debug_gdrom()) printf("\n!\tGDROM: DMAOR has invalid settings (%X) !\n", dmaor);
		//return;
	}
	if(len & 0x1F) {
		if (get_debug_gdrom()) printf("\n!\tGDROM: SB_GDLEN has invalid size (%X) !\n", len);
		return;
	}

	if(0 == len)
	{
		if (get_debug_gdrom()) printf("\n!\tGDROM: Len: %X, Abnormal Termination !\n", len);
	}
	u32 len_backup=len;
	if( 1 == SB_GDDIR )
	{
		while(len)
		{
			u32 buff_size =read_buff.cache_size - read_buff.cache_index;
			if (buff_size==0)
			{
				// The read command has nothing left to give. Falling through to
				// FillReadBuffer() here sets cache_size to 0, so buff_size stays
				// 0, so `len` never decreases: an infinite loop inside the
				// emulator with interrupts still off. The old verify() only
				// trapped that in a debug build; in a release build it span.
				// Stop instead and let the transfer be short -- the bookkeeping
				// below now accounts for what was ACTUALLY moved.
				if (read_params.remaining_sectors==0)
					break;

				//buffer is empty , fill it :)
				FillReadBuffer();

				// Re-read it: FillReadBuffer() just changed both halves of this
				// subtraction, and the stale 0 would waste an iteration.
				buff_size = read_buff.cache_size - read_buff.cache_index;
				if (buff_size==0)
					break;
			}

			//transfer up to len bytes
			if (buff_size>len)
			{
				buff_size=len;
			}
			// The old loop here dispatched WriteMem32_nommu once per 32-bit word
			// -- about 1.9 MILLION calls for a 7.5 MB stage -- because the plain
			// memmove bulk path cannot byte-swap ("endianess mess"). It can now:
			// WriteMemBlock_nommu_ptr_le32 does the swap in the bulk path, so this
			// is one load/stwbrx loop with no dispatch (dc/mem/sh4_mem.cpp).
			//
			// FRAME_PROF: charged to disc, not left in the sh4 residual where it
			// used to read as "the guest is slow during loading". disc now means
			// the whole GD-ROM cost: host read plus the copy into guest RAM.
			FP_T0(_fp_gddma0);
			WriteMemBlock_nommu_ptr_le32(src,
				(u32*)&read_buff.cache[read_buff.cache_index], buff_size);
			FP_ACC(disc, _fp_gddma0);

			read_buff.cache_index+=buff_size;
			src+=buff_size;
			len-=buff_size;
		}
	}
	else
		msgboxf("GDROM: SB_GDDIR %X (TO AICA WAVE MEM?)",MBX_ICONERROR, SB_GDDIR);

	//SB_GDLEN = 0x00000000; //13/5/2k7 -> acording to docs these regs are not updated by hardware
	//SB_GDSTAR = (src + len_backup);

	// What actually moved, not what was asked for: the loop above can now stop
	// early when the read command runs dry, and advancing the pointers by the
	// requested length in that case would silently skip a hole in the data.
	const u32 moved = len_backup - len;

	s_gd_budget = (s_gd_budget > moved) ? (s_gd_budget - moved) : 0;

	SB_GDLEND+= moved;
	SB_GDSTARD+= moved;//(src + len_backup)&0x1FFFFFFF;

	if (SB_GDLEND==gd_len)
	{
		//printf("Streamed GDMA end - %d bytes trasnfered\n",SB_GDLEND);
		SB_GDST=0;//done (kept immediate: a game polling SB_GDST is unaffected,
		          // and clearing it now prevents UpdateGDRom re-entry firing the
		          // end IRQ twice)
		// The DMA end interrupt flag. SCHED preset: schedule it through the
		// deadline queue (ordered relative to the other completions) instead of
		// raising it inline. OFF path is byte-for-byte the legacy behavior.
		if (get_sched_preset() && gdrom_dma_schid != -1)
			sh4_sched_request(gdrom_dma_schid, GDROM_DMA_IRQ_DELAY);
		else
			asic_RaiseInterrupt(holly_GDROM_DMA);
	}
	//Readed ALL sectors
	if (read_params.remaining_sectors==0)
	{
		u32 buff_size =read_buff.cache_size - read_buff.cache_index;
		//And all buffer :p
		if (buff_size==0)
		{
			// GDROM_HANG_FIX (Flycast): a DMA set up longer than its read command
			// is still running here (SB_GDST=1). Finish the packet anyway; the
			// verify() hung the Wii. The DMA keeps waiting, as on hardware.
			if (!get_gdrom_hang_fix_preset())
				verify(!(SB_GDST&1))
			gd_set_state(gds_procpacketdone);
		}
	}
}
//Dma Start
void GDROM_DmaStart(u32 data)
{
	if (SB_GDEN==0)
	{
		if (get_debug_gdrom()) printf("Invalid GD-DMA start, SB_GDEN=0.Ingoring it.\n");
		return;
	}
	// A write of 1 to SB_GDST while a transfer is ALREADY running is a no-op on
	// hardware -- the channel is going, there is nothing to start. The code below
	// used to re-latch SB_GDSTARD/SB_GDLEND from the registers on any such write,
	// which rewinds a transfer already in flight: the sector buffer has advanced
	// but the destination pointer goes back to the top, so the second half of the
	// file lands over the first.
	//
	// This was nearly unreachable while a DMA completed inside a single
	// UpdateGDRom() call. GDROM_DELAY deliberately spreads one over hundreds of
	// milliseconds of emulated time, which turns a theoretical window into a wide
	// open one -- so this is a bug that preset could have introduced by itself.
	if ((SB_GDST&1) && (data&1))
	{
		if (get_debug_gdrom()) printf("[GDR] SB_GDST=1 during a running transfer, ignored\n");
		return;
	}

	SB_GDST|=data&1;

	if (SB_GDST==1)
	{
		SB_GDSTARD=SB_GDSTAR;
		SB_GDLEND=0;

		if (get_debug_gdrom())
		{
			// Bytes the command still owes the DMA. read_params.remaining_sectors
			// alone is NOT that number: gd_set_state() has already prefetched
			// min(count,32) sectors into read_buff, so those sectors are spoken
			// for but no longer counted as remaining. Leaving the prefetch out
			// made every single transfer look like a length mismatch.
			const u32 cached = read_buff.cache_size - read_buff.cache_index;
			const u32 queued = read_params.remaining_sectors * read_params.sector_type
			                 + cached;

			printf("[GDR] DMA start: dest=%08X len=%u (queued %u = %u sectors + %u prefetched)%s\n",
			       SB_GDSTAR,SB_GDLEN,queued,read_params.remaining_sectors,cached,
			       (SB_GDSTAR & 0x1FFFFFFFu) < 0x00200000u
			           ? "   <-- DEST IS BOOT ROM / NULL, THIS TRANSFER IS LOST" : "");

			// A genuine length mismatch is still worth catching: too long and the
			// transfer runs off the end of the queued sectors, too short and the
			// command never reaches procpacketdone.
			if (SB_GDLEN != queued)
				printf("[GDR]   MISMATCH: DMA wants %u bytes, read has %u queued\n",
				       SB_GDLEN,queued);
		}

		//printf("Streamed GDMA start\n");
		UpdateGDRom();
	}
}


void GDROM_DmaEnable(u32 data)
{
	SB_GDEN=data&1;
	if (SB_GDEN==0 && SB_GDST==1)
	{
		if (get_debug_gdrom()) printf("GD-DMA aborted\n");
		SB_GDST=0;
	}
}
//Init/Term/Res
void gdrom_reg_Init()
{
	sb_regs[(SB_GDST_addr-SB_BASE)>>2].flags=REG_32BIT_READWRITE | REG_READ_DATA;
	sb_regs[(SB_GDST_addr-SB_BASE)>>2].writeFunction=GDROM_DmaStart;

	sb_regs[(SB_GDEN_addr-SB_BASE)>>2].flags=REG_32BIT_READWRITE | REG_READ_DATA;
	sb_regs[(SB_GDEN_addr-SB_BASE)>>2].writeFunction=GDROM_DmaEnable;

	// SCHED preset: register the deferred GD-DMA end IRQ callback once. Safe to
	// register even when the preset is off — it is only ever armed under it.
	if (gdrom_dma_schid == -1)
		gdrom_dma_schid = sh4_sched_register(0, gdrom_dma_end_cb);
}
void gdrom_reg_Term()
{

}

void gdrom_reg_Reset(bool Manual)
{
	//huh?
	// GDROM_SPINUP: start the spin-up; only a no-disc drive shows it (BUSY).
	if (get_gdrom_spinup_preset())
	{
		s_gd_spinup_cycles = (s64)SH4_CLOCK_EFF * GD_SPINUP_SECONDS;
		if (gd_disk_type == NoDisk)
			SecNumber.Status = GD_BUSY;
	}
	else
		s_gd_spinup_cycles = 0;
}

