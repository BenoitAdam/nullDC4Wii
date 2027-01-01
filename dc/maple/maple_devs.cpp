#include "types.h"
#include "maple_if.h"
#include "maple_helper.h"
#include "maple_devs.h"
#include "maple_cfg.h"
#include "pad_variants.h"
#include "config/config.h"
#include <time.h>

const char* maple_sega_controller_name = "Dreamcast Controller";
const char* maple_sega_vmu_name = "Visual Memory";
const char* maple_sega_kbd_name = "Emulated Dreamcast Keyboard";
const char* maple_sega_mouse_name = "Emulated Dreamcast Mouse";
const char* maple_sega_dreameye_name_1 = "Dreamcast Camera Flash  Devic";
const char* maple_sega_dreameye_name_2 = "Dreamcast Camera Flash LDevic";
const char* maple_sega_mic_name = "MicDevice for Dreameye";
const char* maple_sega_purupuru_name = "Puru Puru Pack";

const char* maple_sega_brand = "Produced By or Under License From SEGA ENTERPRISES,LTD.";


enum MapleFunctionID
{
	MFID_0_Input		= 0x01000000,		//DC Controller, Lightgun buttons, arcade stick .. stuff like that
	MFID_1_Storage		= 0x02000000,		//VMU , VMS
	MFID_2_LCD			= 0x04000000,		//VMU
	MFID_3_Clock		= 0x08000000,		//VMU
	MFID_4_Mic			= 0x10000000,		//DC Mic (, dreameye too ?)
	MFID_5_ARGun		= 0x20000000,		//Artificial Retina gun ? seems like this one was never developed or smth -- i only remember of lightguns
	MFID_6_Keyboard		= 0x40000000,		//DC Keyboard
	MFID_7_LightGun		= 0x80000000,		//DC Lightgun
	MFID_8_Vibration	= 0x00010000,		//Puru Puru Puur~~~
	MFID_9_Mouse		= 0x00020000,		//DC Mouse
	MFID_10_StorageExt	= 0x00040000,		//Storage ? propably never used
	MFID_11_Camera		= 0x00080000,		//DreamEye
};

enum MapleDeviceCommand
{
	MDC_DeviceRequest	=0x01,			//7 words.Note : Initialises device
	MDC_AllStatusReq	=0x02,			//7 words + device depedant ( seems to be 8 words)
	MDC_DeviceReset		=0x03,			//0 words
	MDC_DeviceKill		=0x04,			//0 words
	MDC_DeviceStatus    =0x05,			//Same as MDC_DeviceRequest ?
	MDC_DeviceAllStatus =0x06,			//Same as MDC_AllStatusReq ?

	//Varius Functions
	MDCF_GetCondition=0x09,				//FT
	MDCF_GetMediaInfo=0x0A,				//FT,PT,3 pad
	MDCF_BlockRead   =0x0B,				//FT,PT,Phase,Block #
	MDCF_BlockWrite  =0x0C,				//FT,PT,Phase,Block #,data ...
	MDCF_GetLastError=0x0D,				//FT,PT,Phase,Block #
	MDCF_SetCondition=0x0E,				//FT,data ...
	MDCF_MICControl	 =0x0F,				//FT,MIC data ...
	MDCF_ARGunControl=0x10,				//FT,AR-Gun data ...
};

enum MapleDeviceRV
{
	MDRS_DeviceStatus=0x05,			//28 words
	MDRS_DeviceStatusAll=0x06,		//28 words + device depedant data
	MDRS_DeviceReply=0x07,			//0 words
	MDRS_DataTransfer=0x08,			//FT,depends on the command

	MDRE_UnknownFunction=0xFE,		//0 words
	MDRE_UnknownCmd=0xFD,			//0 words
	MDRE_TransminAgain=0xFC,		//0 words
	MDRE_FileError=0xFB,			//1 word, bitfield
	MDRE_LCDError=0xFA,				//1 word, bitfield
	MDRE_ARGunError=0xF9,			//1 word, bitfield
};



#define SWAP32(a) ((((a) & 0xff) << 24)  | (((a) & 0xff00) << 8) | (((a) >> 8) & 0xff00) | (((a) >> 24) & 0xff))

//fill in the info
void maple_device::Setup(u32 prt)
{
	maple_port = prt;
	bus_port = maple_GetPort(prt);
	bus_id = maple_GetBusId(prt);
	logical_port[0] = 'A' + bus_id;
	logical_port[1] = bus_port == 5 ? 'x' : '1' + bus_port;
	logical_port[2] = 0;
}
maple_device::~maple_device()
{
	if (config)
		delete config;
}

/*
	Base class with dma helpers and stuff
*/
struct maple_base: maple_device
{
	u8* dma_buffer_out;
	u32* dma_count_out;

	u8* dma_buffer_in;
	u32 dma_count_in;

	void w8(u8 data) { *host_ptr_xor((u8*)dma_buffer_out)=data;dma_buffer_out+=1;dma_count_out[0]+=1; }
	void w16(u16 data) { *host_ptr_xor((u16*)dma_buffer_out)=data;dma_buffer_out+=2;dma_count_out[0]+=2; }
	void w32(u32 data) { *(u32*)dma_buffer_out=data;dma_buffer_out+=4;dma_count_out[0]+=4; }

	void wptr(const void* src,u32 len)
	{
		u8* src8=(u8*)src;
		while(len--)
			w8(*src8++);
	}
	void wstr(const char* str,u32 len)
	{
		size_t ln=strlen(str);
		verify(len>=ln);
		len-=ln;
		while(ln--)
			w8(*str++);

		while(len--)
			w8(0x20);
	}
	
	u8 r8()	  { u8  rv=*host_ptr_xor((u8*)dma_buffer_in);dma_buffer_in+=1;dma_count_in-=1; return rv; }
	u16 r16() { u16 rv=*host_ptr_xor((u16*)dma_buffer_in);dma_buffer_in+=2;dma_count_in-=2; return rv; }
	u32 r32() { u32 rv=*(u32*)dma_buffer_in;dma_buffer_in+=4;dma_count_in-=4; return rv; }
	void rptr(const void* dst,u32 len)
	{
		u8* dst8=(u8*)dst;
		while(len--)
			*dst8++=r8();
	}
	u32 r_count() { return dma_count_in; }

	virtual u32 Dma(u32 Command,u32* buffer_in,u32 buffer_in_len,u32* buffer_out,u32& buffer_out_len)
	{
		dma_buffer_out=(u8*)buffer_out;
		dma_count_out=&buffer_out_len;

		dma_buffer_in=(u8*)buffer_in;
		dma_count_in=buffer_in_len;

		return dma(Command);
	}
	virtual u32 dma(u32 cmd)=0;
};

/*
	Sega Dreamcast Controller
	No error checking of anykind, but works just fine
*/
struct maple_sega_controller: maple_base
{
	// What differs between the standard pad and its Racing Controller / ASCII
	// stick variants (pad_variants.h). The defaults are the standard pad, byte
	// for byte what this used to write.
	virtual u32 get_capabilities() { return 0xfe060f00; }
	virtual const char* get_device_name() { return maple_sega_controller_name; }
	virtual u16 get_device_current(int get_max) { return get_max ? 0x01F4 : 0x01AE; }
	virtual u16 get_buttons(const PlainJoystickState& pjs) { return pjs.kcode; }
	virtual u8 get_axis(int index, const PlainJoystickState& pjs)
	{
		switch (index)
		{
		case 0:  return pjs.trigger[PJTI_R];
		case 1:  return pjs.trigger[PJTI_L];
		case 2:  return pjs.joy[PJAI_X1];
		case 3:  return pjs.joy[PJAI_Y1];
		default: return 0x80;	// not used
		}
	}

	virtual u32 dma(u32 cmd)
	{
		//printf("maple_sega_controller::dma Called 0x%X;Command %d\n",device_instance->port,Command);
		switch (cmd)
		{
		case MDC_DeviceRequest:
			//caps
			//4
			w32(MFID_0_Input);

			//struct data
			//3*4
			w32(get_capabilities());
			w32( 0);
			w32( 0);

			//1	area code
			w8(0xFF);

			//1	direction
			w8(0);
			
			//30
			wstr(get_device_name(),30);

			//60
			wstr(maple_sega_brand,60);

			//2
			w16(get_device_current(0));

			//2
			w16(get_device_current(1));

			return MDRS_DeviceStatus;

			//controller condition
		case MDCF_GetCondition:
			{
				PlainJoystickState pjs;
				config->GetInput(&pjs);
				//caps
				//4
				w32(MFID_0_Input);

				//state data
				//2 key code
				w16(get_buttons(pjs));

				//6 analog axes: R trigger, L trigger, joy X, joy Y, then 2 not used
				for (int axis = 0; axis < 6; axis++)
					w8(get_axis(axis, pjs));
			}

		return MDRS_DataTransfer;

		default:
			printf("UNKOWN MAPLE COMMAND %d\n",cmd);
			return MDRE_UnknownFunction;
		}
	}	
};

/*
	Racing Controller and ASCII arcade stick: the standard pad with another
	description and report, read from the same input (pad_variants.h, after
	Flycast's maple_racing_controller and maple_ascii_stick).
*/
const char* maple_racing_controller_name = "Racing Controller";
const char* maple_ascii_stick_name = "ASCII STICK";

static_assert(PADV_DPAD_UP == PJBI_DPAD_UP && PADV_DPAD_DOWN == PJBI_DPAD_DOWN &&
              PADV_DPAD_LEFT == PJBI_DPAD_LEFT && PADV_DPAD_RIGHT == PJBI_DPAD_RIGHT,
              "pad_variants.h and PlainJoystickState disagree on the d-pad bits");

struct maple_racing_controller : maple_sega_controller
{
	virtual u32 get_capabilities() { return PADV_RACING_CAPS; }
	virtual const char* get_device_name() { return maple_racing_controller_name; }
	virtual u16 get_device_current(int get_max) { return get_max ? 0x0226 : 0x01B8; }	// 55 mA, standby 44 mA
	virtual u16 get_buttons(const PlainJoystickState& pjs)
	{
		return padv_racing_buttons(pjs.kcode, pjs.joy[PJAI_X1]);
	}
	virtual u8 get_axis(int index, const PlainJoystickState& pjs)
	{
		switch (index)
		{
		case 0:  return pjs.trigger[PJTI_R];	// A1: lever, 0 at rest
		case 1:  return pjs.trigger[PJTI_L];	// A2: lever, 0 at rest
		case 2:  return pjs.joy[PJAI_X1];	// A3: the wheel, 0x80 at rest
		default: return 0x80;
		}
	}
};

struct maple_ascii_stick : maple_sega_controller
{
	virtual u32 get_capabilities() { return PADV_ASCII_CAPS; }
	virtual const char* get_device_name() { return maple_ascii_stick_name; }
	virtual u16 get_device_current(int get_max) { return get_max ? 0x0172 : 0x010E; }	// 37 mA, standby 27 mA
	virtual u16 get_buttons(const PlainJoystickState& pjs)
	{
		return padv_ascii_buttons(pjs.kcode, pjs.joy[PJAI_X1], pjs.joy[PJAI_Y1]);
	}
	virtual u8 get_axis(int, const PlainJoystickState&) { return 0x80; }
};

/*
	Sega Dreamcast Visual Memory Unit
	This is pretty much done (?)
*/
struct maple_sega_vmu: maple_base
{
	FILE* file;
	u8 flash_data[128*1024];
	u8 lcd_data[192];
	u8 lcd_data_decoded[48*32];
	
	virtual void OnSetup()
	{
		memset(flash_data,0,sizeof(flash_data));
		memset(lcd_data,0,sizeof(lcd_data));
		wchar temp[512];
		sprintf(temp,"vmu_save_%s.bin",logical_port);
		file=fopen(temp,"rb+");
		if (!file)
		{
			printf("Unable to open vmu save file \"%s\", creating new file\n",temp);
			file=fopen(temp,"wb");
		}

		if (!file)
		{
			printf("Failed to create vmu save file \"%s\"\n",temp);
		}
		else
		{
			fread(flash_data,1,sizeof(flash_data),file);
		}
	}
	virtual ~maple_sega_vmu()
	{
		if (file) fclose(file);
	}
	virtual u32 dma(u32 cmd)
	{
		//printf("maple_sega_vmu::dma Called for port 0x%X, Command %d\n",device_instance->port,Command);
		switch (cmd)
		{
		case MDC_DeviceRequest:
			{
				//caps
				//4
				w32(MFID_1_Storage | MFID_2_LCD | MFID_3_Clock);

				//struct data
				//3*4
				w32( 0x403f7e7e);	//for clock
				w32( 0x00100500);	//for LCD
				w32( 0x00410f00);	//for storage
				//1	area code
				w8(0xFF);
				//1	direction
				w8(0);
				//30
				wstr(maple_sega_vmu_name,30);

				//60
				wstr(maple_sega_brand,60);

				//2
				w16(0x007c); 

				//2
				w16(0x0082); 

				return MDRS_DeviceStatus;
			}

			//in[0] is function used
			//out[0] is function used
		case MDCF_GetMediaInfo:
			{
				u32 function=r32();
				switch(function)
				{
				case MFID_1_Storage:
					{
						w32(MFID_1_Storage);
						
						//total_size;
						w16(0xff);
						//partition_number;
						w16(0);
						//system_area_block;
						w16(0xFF);
						//fat_area_block;
						w16(0xfe);
						//number_fat_areas_block;
						w16(1);
						//file_info_block;
						w16(0xfd);
						//number_info_blocks;
						w16(0xd);
						//volume_icon;
						w8(0);
						//reserved1;
						w8(0);
						//save_area_block;
						w16(0xc8);
						//number_of_save_blocks;
						w16(0x1f);
						//reserverd0 (something for execution files?)
						w32(0);

						return MDRS_DataTransfer;//data transfer
					}
					break;

				case MFID_2_LCD:
					{
						u32 pt=r32();
						if (pt!=0)
						{
							printf("VMU: MDCF_GetMediaInfo -> bad input |%08X|, returning MDRE_UnknownCmd\n",pt);
							return MDRE_UnknownCmd;
						}
						else
						{
							w32(MFID_2_LCD);

							w8(47);					//X dots -1
							w8(31);					//Y dots -1
							w8(((1)<<4) | (0));		//1 Color, 0 contrast levels
							w8(0);					//Padding
							
							return MDRS_DataTransfer;
						}
					}
					break;

				default:
					printf("VMU: MDCF_GetMediaInfo -> Bad function used |%08X|, returning -2\n",function);
					return MDRE_UnknownFunction;//bad function
				}
			}
			break;

		case MDCF_BlockRead:
			{
				u32 function=r32();
				switch(function)
				{
				case MFID_1_Storage:
					{
						w32(MFID_1_Storage);
						u32 xo=r32();
						u32 Block = (SWAP32(xo))&0xffff;
						w32(xo);

						if (Block>255)
						{
							printf("Block read : %d\n",Block);
							printf("BLOCK READ ERROR\n");
							Block&=255;
						}
						wptr(flash_data+Block*512,512);

						return MDRS_DataTransfer;//data transfer
					}
					break;

				case MFID_2_LCD:
					{
						w32(MFID_2_LCD);
						w32(r32()); // mnn ?
						wptr(flash_data,192);
						
						return MDRS_DataTransfer;//data transfer
					}
					break;

				case MFID_3_Clock:
					{
						if (r32()!=0)
						{
							printf("VMU: Block read: MFID_3_Clock : invalid params \n");
							return MDRE_TransminAgain;		//invalid params
						}
						else
						{
							w32(MFID_3_Clock);

							time_t now;
							time(&now);
							tm* timenow=localtime(&now);
							
							u8* timebuf=dma_buffer_out;

							w8((timenow->tm_year+1900)%256);
							w8((timenow->tm_year+1900)/256);

							w8(timenow->tm_mon+1);
							w8(timenow->tm_mday);

							w8(timenow->tm_hour);
							w8(timenow->tm_min);
							w8(timenow->tm_sec);
							w8(0);

							printf("VMU: CLOCK Read-> datetime is %04d/%02d/%02d ~ %02d:%02d:%02d!\n",timebuf[0]+timebuf[1]*256,timebuf[2],timebuf[3],timebuf[4],timebuf[5],timebuf[6]);

							return MDRS_DataTransfer;//transfer reply ...
						}
					}
					break;

				default:
					printf("VMU: cmd MDCF_BlockRead -> Bad function |%08X| used, returning -2\n",function);
					return MDRE_UnknownFunction;//bad function
				}
			}
			break;

		case MDCF_BlockWrite:
			{
				switch(r32())
				{
					case MFID_1_Storage:
					{
						u32 bph=r32();
						u32 Block = (SWAP32(bph))&0xffff;
						u32 Phase = ((SWAP32(bph))>>16)&0xff; 
						u32 write_adr=Block*512+Phase*(512/4);
						u32 write_len=r_count();
						rptr(&flash_data[write_adr],write_len);

						if (file)
						{
							fseek(file,write_adr,SEEK_SET);
							fwrite(&flash_data[write_adr],1,write_len,file);
							fflush(file);
						}
						else
						{
							printf("Failed to save vmu %s data\n",logical_port);
						}
						return MDRS_DeviceReply;//just ko
					}
					break;
					

					case MFID_2_LCD:
					{
						r32(); // skip unused word
						rptr(lcd_data,192);
						
						u8 white=0xff,black=0x00;

						for(int y=0;y<32;++y)
						{
							u8* dst=lcd_data_decoded+y*48;
							u8* src=lcd_data+6*y+5;
							for(int x=0;x<6;++x)
							{
								u8 col=*src--;
								for(int l=0;l<8;l++)
								{
									*dst++=col&1?black:white;
									col>>=1;
								}
							}
						}
						config->SetImage(lcd_data_decoded);
#if 0
						//Update lcd window
						if (!dev->lcd.visible)
						{
							dev->lcd.visible=true;
							ShowWindow(dev->lcd.handle,SHOW_OPENNOACTIVATE);
						}
						
							
							InvalidateRect(dev->lcd.handle,NULL,FALSE);
						}

						//Logitech G series stuff start
	#ifdef _HAS_LGLCD_
						{
							lgLcdBitmap160x43x1 bmp;
							bmp.hdr.Format = LGLCD_BMP_FORMAT_160x43x1;

							const BYTE white=0x00;
							const BYTE black=0xFF;

							//make it all black...
							memset(bmp.pixels,black,sizeof(bmp.pixels));

							//decode from the vmu
							for(int y=0;y<32;++y)
							{
								BYTE *dst=bmp.pixels+5816+((-y)*(48+112)); //ugly way to make things look right :p
								BYTE *src=dev->lcd.data+6*y+5;
								for(int x=0;x<48/8;++x)
								{
									BYTE val=*src;
									for(int m=0;m<8;++m)
									{
										if(val&(1<<(m)))
											*dst++=black;
										else
											*dst++=white;
									}
									--src;
								}
							}

							//Set the damned bits
							res = lgLcdUpdateBitmap(openContext.device, &bmp.hdr, LGLCD_ASYNC_UPDATE(LGLCD_PRIORITY_NORMAL));
						}
	#endif
						//Logitech G series stuff end
#endif
						return  MDRS_DeviceReply;//just ko
					}
					break;

					case MFID_3_Clock:
					{
						if (r32()!=0 || r_count()!=8)
							return MDRE_TransminAgain;	//invalid params ...
						else
						{
							u8 timebuf[8];
							rptr(timebuf,8);
							printf("VMU: CLOCK Write-> datetime is %04d/%02d/%02d ~ %02d:%02d:%02d! Nothing set tho ...\n",timebuf[0]+timebuf[1]*256,timebuf[2],timebuf[3],timebuf[4],timebuf[5],timebuf[6]);
							return  MDRS_DeviceReply;//ok !
						}
					}
					break;

					default:
					{
						printf("VMU: cmd MDCF_BlockWrite -> Bad function used, returning MDRE_UnknownFunction\n");
						return  MDRE_UnknownFunction;//bad function
					}
				}
			}
			break;

		case MDCF_GetLastError:
			return MDRS_DeviceReply;//just ko

		case MDCF_SetCondition:
			{
				switch(r32())
				{
				case MFID_3_Clock:
					{
						u32 bp=r32();
						if (bp)
						{
							printf("BEEP : %08X\n",bp);
						}
						return  MDRS_DeviceReply;//just ko
					}
					break;

				default:
					{
						printf("VMU: cmd MDCF_SetCondition -> Bad function used, returning MDRE_UnknownFunction\n");
						return MDRE_UnknownFunction;//bad function
					}
					break;
				}
			}


		default:
			printf("unknown MAPLE COMMAND %d\n",cmd);
			return MDRE_UnknownCmd;
		}
	}	
};

/*
	Sega Dreamcast Jump Pack (Puru Puru Pack)
	Follows Flycast's maple_sega_purupuru. The game's vibration command goes to
	config->SetVibration(), which drives the pads' motors (drkMapleRumble.cpp).
*/
struct maple_sega_purupuru : maple_base
{
	u16 AST = 19;			// auto-stop time, in quarter seconds
	u16 AST_ms = 5000;
	u32 VIBSET = 0;

	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		case MDC_DeviceRequest:
		case MDC_AllStatusReq:
			//caps
			//4
			w32(MFID_8_Vibration);

			//struct data
			//3*4
			w32(0x00000101);
			w32(0);
			w32(0);

			//1	area code
			w8(0xFF);
			//1	direction
			w8(0);

			wstr(maple_sega_purupuru_name,30);
			wstr(maple_sega_brand,60);

			//2 standby current (20 mA)
			w16(0x00C8);
			//2 maximum current (160 mA)
			w16(0x0640);

			if (cmd == MDC_AllStatusReq)
			{
				const char* extra = "Version 1.000,1998/11/10,315-6211-AH   ,Vibration Motor:1,Fm:4 - 30Hz,Pow:7     ";
				wptr(extra, strlen(extra));
				return MDRS_DeviceStatusAll;
			}
			return MDRS_DeviceStatus;

		//last vibration command
		case MDCF_GetCondition:
			w32(MFID_8_Vibration);
			w32(VIBSET);
			return MDRS_DataTransfer;

		case MDCF_GetMediaInfo:
			w32(MFID_8_Vibration);
			// PuruPuru vib specs
			w32(0x3B07E010);
			return MDRS_DataTransfer;

		case MDCF_BlockRead:
			w32(MFID_8_Vibration);
			w32(0);
			w16(2);
			w16(AST);
			return MDRS_DataTransfer;

		case MDCF_BlockWrite:
			{
				// function, pt/phase/block, 2 bytes, then the auto-stop time
				r32();
				r32();
				r8();
				r8();
				AST = r8();
				AST_ms = AST * 250 + 250;
			}
			return MDRS_DeviceReply;

		case MDCF_SetCondition:
			{
				r32();			// function
				VIBSET = r32();

				u32 POW_POS = (VIBSET >> 8) & 0x7;
				u32 POW_NEG = (VIBSET >> 12) & 0x7;
				u32 FREQ = (VIBSET >> 16) & 0xFF;
				s32 INC = (VIBSET >> 24) & 0xFF;
				if (VIBSET & 0x8000)			// INH
					INC = -INC;
				else if (!(VIBSET & 0x0800))	// EXH
					INC = 0;
				bool CNT = (VIBSET & 1) != 0;
				u32 POW_MAX = POW_POS > POW_NEG ? POW_POS : POW_NEG;
				s32 INC_ABS = INC < 0 ? -INC : INC;

				float power = (POW_POS + POW_NEG) / 7.0f;
				if (power > 1.0f)
					power = 1.0f;

				u32 duration_ms;
				if (FREQ > 0 && (!CNT || INC))
				{
					u32 d = 1000 * (INC ? INC_ABS * POW_MAX : 1) / FREQ;
					duration_ms = d < AST_ms ? d : AST_ms;
				}
				else
					duration_ms = AST_ms;

				float inclination;
				if (INC == 0 || power == 0)
					inclination = 0.0f;
				else
					inclination = FREQ / (1000.0f * INC * POW_MAX);

				config->SetVibration(power, inclination, duration_ms);
			}
			return MDRS_DeviceReply;

		case MDC_DeviceReset:
		case MDC_DeviceKill:
			return MDRS_DeviceReply;

		default:
			printf("maple_sega_purupuru: unknown command %d\n", cmd);
			return MDRE_UnknownCmd;
		}
	}
};

// ============================================================================
// Microphone (Seaman)
// Maple function: MFID_4_Mic. Follows Flycast's maple_microphone. Sampling is
// switched on and off by Basic_Control, Get_Sampling_Data returns up to 240
// 16-bit samples (11025 Hz, or 8000 Hz). The samples come from a USB microphone
// through drkMapleMic.cpp.
// ============================================================================
extern "C" void Mic_Start(int eight_khz);
extern "C" void Mic_Stop(void);
extern "C" unsigned int Mic_Read(unsigned char* bytes, unsigned int max_samples);

struct maple_microphone : maple_base
{
	u32 gain;
	bool sampling;
	bool eight_khz;

	virtual ~maple_microphone()
	{
		if (sampling)
			Mic_Stop();
	}

	virtual void OnSetup()
	{
		gain = 0xf;
		sampling = false;
		eight_khz = false;
	}

	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		case MDC_DeviceRequest:
		case MDC_AllStatusReq:
			//caps
			//4
			w32(MFID_4_Mic);

			//struct data
			//3*4
			w32(0xf0000000);
			w32(0);
			w32(0);

			//1	area code
			w8(0xFF);
			//1	direction
			w8(0);

			wstr(maple_sega_mic_name, 30);
			wstr(maple_sega_brand, 60);

			//2 standby current (30 mA)
			w16(0x012C);
			//2 maximum current (30 mA)
			w16(0x012C);

			return cmd == MDC_DeviceRequest ? MDRS_DeviceStatus : MDRS_DeviceStatusAll;

		case MDC_DeviceReset:
			if (sampling)
				Mic_Stop();
			OnSetup();
			return MDRS_DeviceReply;

		case MDCF_MICControl:
			{
				u32 function = r32();
				if (function != MFID_4_Mic)
				{
					printf("maple_microphone: unhandled function %08X\n", function);
					return MDRE_UnknownFunction;
				}

				u32 subcommand = r8();
				u32 dt1 = r8();
				r16();			// dt23, unused

				switch (subcommand)
				{
				case 0x01:		// Get_Sampling_Data
					{
						gain = dt1;
						w32(MFID_4_Mic);

						u8 micdata[240 * 2];
						memset(micdata, 0, sizeof(micdata));
						u32 samples = sampling ? Mic_Read(micdata, 240) : 0;

						//32 bit header
						//status: bit   7      6     5 4      3      2    1    0
						//        name  EX_BIT SBFOV 0 14LSB1 14LSB0 SMPL ulaw Fs
						w8((sampling << 2) | eight_khz);
						w8(gain);
						w8(0);			// unused
						w8(samples);	// sample count (max 240)

						wptr(micdata, ((samples + 1) >> 1) << 2);

						return MDRS_DataTransfer;
					}

				case 0x02:		// Basic_Control
					eight_khz = ((dt1 >> 2) & 3) == 1;
					if (((dt1 & 0x80) == 0x80) != sampling)
					{
						sampling = (dt1 & 0x80) == 0x80;
						if (sampling)
							Mic_Start(eight_khz);
						else
							Mic_Stop();
					}
					return MDRS_DeviceReply;

				case 0x03:		// AMP_GAIN
					gain = dt1;
					return MDRS_DeviceReply;

				case 0x04:		// EXTU_BIT
				case 0x05:		// Volume_Mode
				case MDRE_TransminAgain:
					return MDRS_DeviceReply;

				default:
					printf("maple_microphone: unhandled subcommand %02X dt1 %02X\n", subcommand, dt1);
					return MDRE_UnknownFunction;
				}
			}

		case MDC_DeviceKill:
			return MDRS_DeviceReply;

		default:
			printf("maple_microphone: unknown command %d\n", cmd);
			return MDRE_UnknownCmd;
		}
	}
};

// ============================================================================
// External update functions defined in the special device .cpp files.
// Called once per Maple poll (GetCondition) per active port.
// ============================================================================
void UpdateLightGunState(u32 port);
void UpdateMaracasState(u32 port);
void UpdateKeyboardState(u32 port);
void UpdateFishingRodState(u32 port);

// Exposed from drkMapleLightGun.cpp for coordinate reporting
extern "C" u16 GetLightGunX(int port);
extern "C" u16 GetLightGunY(int port);

// DC_KeyboardReport layout (mirrors USB HID boot protocol, same as DC Maple).
// The full definition lives in drkMapleKeyboard.cpp; we redeclare it here so
// maple_keyboard::dma() can read the fields without pulling in that header.
struct DC_KeyboardReport
{
	u8 modifiers;
	u8 leds;
	u8 keys[6];
};

// Exposed from drkMapleKeyboard.cpp for key-code reporting
extern "C" const DC_KeyboardReport* GetKeyboardReport(int port);

// ============================================================================
// Light Gun (Dreamcast "Stunner" / gun peripheral)
//
// Real hardware notes (from Maple bus captures):
//   MDC_DeviceRequest function word: MFID_7_LightGun only (NOT combined with
//   MFID_0_Input — that combination is not a real DC device and confuses BIOS).
//
//   MDCF_GetCondition response layout (10 bytes after the function word):
//     u32  function   = MFID_7_LightGun
//     u16  buttons    (active-low, same bit layout as standard controller)
//     u16  gun_x      (0-639 NTSC; 0xFFFF = off-screen / missed)
//     u16  gun_y      (0-479 NTSC; 0xFFFF = off-screen / missed)
//   Total data words: 3 (12 bytes, last 2 bytes are the two u16 coords packed
//   after the button u16 — all naturally aligned).
//
//   MDC_AllStatusReq / MDC_DeviceStatus: BIOS probes these during enumeration.
//   We respond the same as MDC_DeviceRequest to avoid a hang.
// ============================================================================
const char* maple_sega_lightgun_name = "Dreamcast Gun";

struct maple_lightgun : maple_base
{
	// Writes the standard device descriptor words (shared by DeviceRequest,
	// DeviceStatus, AllStatusReq so we don't repeat ourselves).
	void WriteDescriptor()
	{
		// Function type: light gun only — NOT combined with MFID_0_Input.
		// Real Stunner advertises MFID_7_LightGun exclusively.
		w32(MFID_7_LightGun);

		// Capability sub-words (light gun has no extra capability data)
		w32(0x00000000);
		w32(0x00000000);
		w32(0x00000000);

		w8(0xFF);   // Area code (world)
		w8(0x00);   // Direction

		wstr(maple_sega_lightgun_name, 30);
		wstr(maple_sega_brand,         60);

		w16(0x01AE); // Standby power
		w16(0x01F4); // Max power
	}

	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		// ----------------------------------------------------------------
		// Device enumeration — BIOS sends all three of these during boot.
		// Respond identically for each so enumeration always succeeds.
		// ----------------------------------------------------------------
		case MDC_DeviceRequest:
		case MDC_DeviceStatus:
		case MDC_AllStatusReq:
			printf("[LightGun] MDC_DeviceRequest/Status cmd=0x%02X port=%d\n", cmd, bus_id);
			WriteDescriptor();
			return MDRS_DeviceStatus;

		case MDC_DeviceReset:
		case MDC_DeviceKill:
			printf("[LightGun] Reset/Kill cmd=0x%02X port=%d\n", cmd, bus_id);
			return MDRS_DeviceReply;

		// ----------------------------------------------------------------
		// Input poll — called every frame by the game
		// ----------------------------------------------------------------
		case MDCF_GetCondition:
			{
				PlainJoystickState pjs;
				config->GetInput(&pjs); // -> UpdateLightGunState()

				u16 gx = GetLightGunX(bus_id);
				u16 gy = GetLightGunY(bus_id);

				printf("[LightGun] GetCondition port=%d kcode=0x%04X x=%d y=%d\n",
				       bus_id, pjs.kcode, gx, gy);

				// Function word
				w32(MFID_7_LightGun);

				// Button state (active-low)
				w16(pjs.kcode);

				// Gun coordinates
				w16(gx);  // 0-639 or 0xFFFF
				w16(gy);  // 0-479 or 0xFFFF

				// Pad to 4-byte boundary (one dummy byte — total data = 12 bytes = 3 words)
				w16(0x0000);
			}
			return MDRS_DataTransfer;

		default:
			printf("[LightGun] UNKNOWN cmd=0x%02X port=%d\n", cmd, bus_id);
			return MDRE_UnknownFunction;
		}
	}
};

// ============================================================================
// Maracas (Samba de Amigo)
// Maple function: MFID_0_Input
// Height encoded in joyx/joyy; shake in lt/rt.
// ============================================================================
const char* maple_sega_maracas_name = "Maracas Controller";

struct maple_maracas : maple_base
{
	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		case MDC_DeviceRequest:
			w32(MFID_0_Input);

			w32(0xfe060f00);
			w32(0);
			w32(0);

			w8(0xFF);
			w8(0);

			wstr(maple_sega_maracas_name, 30);
			wstr(maple_sega_brand, 60);

			w16(0x01AE);
			w16(0x01F4);

			return MDRS_DeviceStatus;

		case MDCF_GetCondition:
			{
				PlainJoystickState pjs;
				config->GetInput(&pjs);   // calls UpdateMaracasState via MapleConfigMap

				w32(MFID_0_Input);

				// Button state
				w16(pjs.kcode);

				// Shake on trigger bytes (255 = shaking)
				w8(pjs.trigger[PJTI_R]);  // right maraca shake
				w8(pjs.trigger[PJTI_L]);  // left  maraca shake

				// Height on analog axes (centered at 0x80)
				w8(pjs.joy[PJAI_X1]);     // left  maraca height
				w8(pjs.joy[PJAI_Y1]);     // right maraca height

				// Unused analog axes (centered)
				w8(0x80);
				w8(0x80);
			}
			return MDRS_DataTransfer;

		default:
			printf("maple_maracas: unknown command %d\n", cmd);
			return MDRE_UnknownFunction;
		}
	}
};

// ============================================================================
// Keyboard (Typing of the Dead)
// Maple function: MFID_6_Keyboard
// Reports USB HID key codes directly — DC keyboard IS a USB HID keyboard.
// ============================================================================
const char* maple_sega_keyboard_name_local = "Emulated Dreamcast Keyboard";

// Keyboard layout reported to the game (Flycast's KeyboardLayout numbering):
// 1=JP 2=US 3=UK 4=GE 5=FR 6=IT 7=SP 8=SW 9=CH 10=NL 11=PT. nullDC.cfg,
// [nullDC] Keyboard.Layout, default 2 (US). The Japanese release of a typing
// game may refuse anything but a Japanese keyboard, so this is the knob.
// That is for the KEYBOARD LAYOUT preset on US. FR / DE / IT always report US,
// because usbkbd_layout.h has already turned the keys into US ones; JP reports JP.
extern "C" int get_keyboard_layout_preset();	// wii/main.cpp: 0=US 1=FR 2=DE 3=IT 4=JP
static u8 keyboard_layout()
{
	int preset = get_keyboard_layout_preset();
	if (preset == 4)
		return 1;
	if (preset != 0)
		return 2;

	static s32 layout = -1;
	if (layout < 0)
	{
		layout = cfgLoadInt("nullDC", "Keyboard.Layout", 2);
		if (layout < 1 || layout > 11)
			layout = 2;
	}
	return (u8)layout;
}

struct maple_keyboard : maple_base
{
	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		case MDC_DeviceRequest:
		case MDC_AllStatusReq:
			//caps
			//4
			w32(MFID_6_Keyboard);

			//struct data
			//3*4 (Flycast maple_keyboard): layout, key count code, 0,
			//0x80 = the keyboard controls its own LEDs
			w8(keyboard_layout());
			switch (keyboard_layout())
			{
			case 1:  w8(2); break;	// JP: 92 keys
			case 2:  w8(5); break;	// US: 104 keys
			default: w8(6); break;	// others: 105 keys
			}
			w8(0);
			w8(0x80);
			w32(0);
			w32(0);

			//1	area code
			w8(0xFF);
			//1	direction
			w8(0);

			wstr(maple_sega_keyboard_name_local, 30);
			wstr(maple_sega_brand, 60);

			//2 standby current (43 mA)
			w16(0x01AE);
			//2 maximum current (50.1 mA)
			w16(0x01F5);

			return cmd == MDC_DeviceRequest ? MDRS_DeviceStatus : MDRS_DeviceStatusAll;

		case MDCF_GetCondition:
			{
				// Trigger the platform update so key state is fresh
				config->GetInput(nullptr);

				int port = bus_id;
				const DC_KeyboardReport* kr = GetKeyboardReport(port);

				w32(MFID_6_Keyboard);

				if (kr)
				{
					w8(kr->modifiers);
					w8(kr->leds);
					for (int i = 0; i < 6; i++)
						w8(kr->keys[i]);
				}
				else
				{
					// No report available — send all-keys-up
					w8(0); // modifiers
					w8(0); // leds
					for (int i = 0; i < 6; i++)
						w8(0);
				}
			}
			return MDRS_DataTransfer;

		case MDC_DeviceReset:
		case MDC_DeviceKill:
			return MDRS_DeviceReply;

		default:
			printf("maple_keyboard: unknown command %d\n", cmd);
			return MDRE_UnknownCmd;
		}
	}
};

// ============================================================================
// Fishing Rod (Sega Bass Fishing)
// Maple function: MFID_0_Input
// Cast state on kcode bit B, reel speed on rt, rod direction on joyx/joyy,
// cast tension on lt.
// ============================================================================
const char* maple_sega_fishingrod_name = "Fishing Controller";

struct maple_fishing_rod : maple_base
{
	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		case MDC_DeviceRequest:
			w32(MFID_0_Input);

			w32(0xfe060f00);
			w32(0);
			w32(0);

			w8(0xFF);
			w8(0);

			wstr(maple_sega_fishingrod_name, 30);
			wstr(maple_sega_brand, 60);

			w16(0x01AE);
			w16(0x01F4);

			return MDRS_DeviceStatus;

		case MDCF_GetCondition:
			{
				PlainJoystickState pjs;
				config->GetInput(&pjs);   // calls UpdateFishingRodState via MapleConfigMap

				w32(MFID_0_Input);

				// Button state (cast = B bit, etc.)
				w16(pjs.kcode);

				// rt = reel speed (0-255), lt = cast tension (0-255)
				w8(pjs.trigger[PJTI_R]);  // reel speed
				w8(pjs.trigger[PJTI_L]);  // cast tension

				// Rod tip direction
				w8(pjs.joy[PJAI_X1]);     // horizontal
				w8(pjs.joy[PJAI_Y1]);     // vertical

				// Unused
				w8(0x80);
				w8(0x80);
			}
			return MDRS_DataTransfer;

		default:
			printf("maple_fishing_rod: unknown command %d\n", cmd);
			return MDRE_UnknownFunction;
		}
	}
};

// ============================================================================
// Mouse
// Maple function: MFID_9_Mouse. Follows Flycast's maple_mouse: three buttons
// (active-low byte) and 10 bit axes centred on 0x200 holding the movement since
// the previous poll. The values come from drkMapleMouse.cpp.
// ============================================================================
extern "C" void GetMouseReport(int port, u8* buttons, int* x, int* y, int* wheel);

static u16 mouse_axis_cvt(int delta)
{
	int v = delta + 0x200;
	if (v < 0)     v = 0;
	if (v > 0x3FF) v = 0x3FF;
	return (u16)v;
}

struct maple_mouse : maple_base
{
	virtual u32 dma(u32 cmd)
	{
		switch (cmd)
		{
		case MDC_DeviceRequest:
		case MDC_AllStatusReq:
			//caps
			//4
			w32(MFID_9_Mouse);

			//struct data
			//3*4
			w32(0x00070E00);	// Mouse, 3 buttons, 3 axes
			w32(0);
			w32(0);
			//1	area code
			w8(0xFF);
			//1	direction
			w8(0);

			wstr(maple_sega_mouse_name, 30);
			wstr(maple_sega_brand, 60);

			//2 standby current (40 mA)
			w16(0x0190);
			//2 maximum current (50 mA)
			w16(0x01F4);

			return cmd == MDC_DeviceRequest ? MDRS_DeviceStatus : MDRS_DeviceStatusAll;

		case MDCF_GetCondition:
			{
				// Trigger the platform update so the movement is fresh
				config->GetInput(nullptr);

				u8 buttons;
				int x, y, wheel;
				GetMouseReport(bus_id, &buttons, &x, &y, &wheel);

				w32(MFID_9_Mouse);
				// buttons, active low: bit 1 right, bit 2 left, bit 3 middle
				w8(buttons);
				// options
				w8(0);
				// axes overflow
				w8(0);
				// reserved
				w8(0);
				// axis 1 horizontal, axis 2 vertical, axis 3 wheel (0-$3FF, little endian)
				w16(mouse_axis_cvt(x));
				w16(mouse_axis_cvt(y));
				w16(mouse_axis_cvt(wheel));
				// axes 4-8 are not used
				for (int i = 0; i < 5; i++)
					w16(mouse_axis_cvt(0));
			}
			return MDRS_DataTransfer;

		case MDC_DeviceReset:
		case MDC_DeviceKill:
			return MDRS_DeviceReply;

		default:
			printf("maple_mouse: unknown command %d\n", cmd);
			return MDRE_UnknownCmd;
		}
	}
};

// ============================================================================
maple_device* maple_Create(MapleDeviceType type)
{
	maple_device* rv=0;
	switch(type)
	{
	case MDT_SegaController:
		rv=new maple_sega_controller();
		break;

	case MDT_SegaVMU:
		rv = new maple_sega_vmu();
		break;

	case MDT_PurupuruPack:
		rv = new maple_sega_purupuru();
		break;

	case MDT_Microphone:
		rv = new maple_microphone();
		break;

	case MDT_LightGun:
		rv = new maple_lightgun();
		break;

	case MDT_Maracas:
		rv = new maple_maracas();
		break;

	case MDT_Keyboard:
		rv = new maple_keyboard();
		break;

	case MDT_FishingRod:
		rv = new maple_fishing_rod();
		break;

	case MDT_Mouse:
		rv = new maple_mouse();
		break;

	case MDT_RacingController:
		rv = new maple_racing_controller();
		break;

	case MDT_AsciiStick:
		rv = new maple_ascii_stick();
		break;

	default:
		return 0;
	}

	return rv;
}