#include "common.h"
#include "cdi.h"
#include "mds.h"
#include "iso9660.h"
#include "usbdisc.h"
#include "ioctl.h"
#include "os_base.h"

extern "C" int get_gdrom_hang_fix_preset();   // wii/main.cpp, GDROM_HANG_FIX (ConvertSector 2340)
extern "C" int get_toc_fix_preset();          // wii/main.cpp, TOC_FIX (ConvToc)

u32 NullDriveDiscType;
DriveIF* CurrDrive;
DriveIF drives[]=
{
	{
		//burned disc in a USB CD/DVD drive (first, so the "usbdisc" pseudo path never reaches the file readers;
		//it refuses every real path at once)
		usbdisc_DriveReadSector,
		usbdisc_DriveGetTocInfo,
		usbdisc_DriveGetDiscType,
		usbdisc_GetSessionsInfo,
		usbdisc_init,
		usbdisc_term,
		"USB disc drive reader"
	},
	{
		//cdi
		cdi_DriveReadSector,
			cdi_DriveGetTocInfo,
			cdi_DriveGetDiscType,
			cdi_GetSessionsInfo,
			cdi_init,
			cdi_term,
			"CDI reader"
	},
	{
		//cdi
		mds_DriveReadSector,
		mds_DriveGetTocInfo,
		mds_DriveGetDiscType,
		mds_GetSessionsInfo,
		mds_init,
		mds_term,
		"NRG/MDS/MDF reader"
	},
	{
		//iso
		iso_DriveReadSector,
		iso_DriveGetTocInfo,
		iso_DriveGetDiscType,
		iso_GetSessionsInfo,
		iso_init,//these need to be filled
		iso_term,
		"ISO reader"
	},
};

u8 q_subchannel[96];

u32 settings_PatchRegion=1;

// FLASH_BROADCAST: the disc's own IP.BIN area symbols, saved before the patch
// below turns every GDI into "JUE". Without this the "disc" rule saw J/U on
// every GDI and forced 60 Hz even for EU-only discs (South Park Rally PAL then
// refused to run: "cannot be run on an NTSC console").
char g_gdi_orig_area[8] = { 0 };
bool g_gdi_orig_area_valid = false;

void PatchRegion_0(u8* sector,int size)
{
	if (size==2048)
	{
		memcpy(g_gdi_orig_area,&sector[0x30],8);
		g_gdi_orig_area_valid = true;
	}

	if (settings_PatchRegion==0)
		return;

	u8* usersect=sector;

	if (size!=2048)
	{
		printf("PatchRegion_0 -> sector size %d , skiping patch\n",size);
	}

	//patch meta info
	u8* p_area_symbol=&usersect[0x30];
	memcpy(p_area_symbol,"JUE        ",8);
}
void PatchRegion_6(u8* sector,int size)
{
	if (settings_PatchRegion==0)
		return;

	u8* usersect=sector;

	if (size!=2048)
	{
		printf("PatchRegion_6 -> sector size %d , skiping patch\n",size);
	}

	//patch area symbols
	u8* p_area_text=&usersect[0x700];
	memcpy(&p_area_text[4],"For JAPAN,TAIWAN,PHILIPINES.",28);
	memcpy(&p_area_text[4 + 32],"For USA and CANADA.         ",28);
	memcpy(&p_area_text[4 + 32 + 32],"For EUROPE.                 ",28);
}
bool ConvertSector(u8* in_buff , u8* out_buff , int from , int to,int sector)
{
	//if no convertion
	if (to==from)
	{
		memcpy(out_buff,in_buff,to);
		return true;
	}
	//get subchannel data, if any
	if (from==2448)
	{
		memcpy(q_subchannel,in_buff+2352,96);
		from-=96;
	}
	switch (to)
	{
	case 2048:
		{
			verify(from>=2048);
			verify((from==2448) || (from==2352) || (from==2336));
			if ((from == 2352) || (from == 2448))
			{
				if (in_buff[15]==1)
				{
					memcpy(out_buff,&in_buff[0x10],2048); //0x10 -> mode1
				}
				else
					memcpy(out_buff,&in_buff[0x18],2048); //0x18 -> mode2 (all forms ?)
			}
			else
				memcpy(out_buff,&in_buff[0x8],2048);	//hmm only possible on mode2.Skip the mode2 header
		}
		break;
	case 2340:
		// GDROM_HANG_FIX (flycastPS3 3.3f): the 2340-byte read (header +
		// subheader + data) that gdromv3.cpp already requests for one CD_READ
		// form fell to "not supported" below and left the buffer untouched --
		// the game got whatever was there before. From a raw sector: skip the
		// 12-byte sync. Other source sizes keep the old behaviour.
		if (get_gdrom_hang_fix_preset() && from == 2352)
		{
			memcpy(out_buff,&in_buff[12],2340);
			break;
		}
		printf("Sector convertion from %d to %d not supported \n", from , to);
		break;
	case 2352:
		//if (from >= 2352)
		{
			memcpy(out_buff,&in_buff[0],2352);
		}
		break;
	default :
		printf("Sector convertion from %d to %d not supported \n", from , to);
		break;
	}

	return true;
}

bool InitDrive_(char* fn)
{
	if (CurrDrive !=0 && CurrDrive->Inited==true)
	{
		//Terminate
		CurrDrive->Inited=false;
		CurrDrive->Term();
	}

	CurrDrive=0;

	for (u32 i=0;i<sizeof(drives)/sizeof(drives[0]);i++)
	{
		if (drives[i].Init(fn))
		{
			NullDriveDiscType=Busy;
			NotifyEvent_gdrom(DiskChange,0);
//			Sleep(400); //busy for a bit

			CurrDrive=&drives[i];
			CurrDrive->Inited=true;
			printf("Using %s \n",CurrDrive->name);
			return true;
		}
	}
	//CurrDrive=&drives[Iso];
	NullDriveDiscType=NoDisk; //no disc :)
	return false;
}

#include "cl/cl.h"

bool InitDrive(u32 fileflags)
{
	wchar fn[512];
	
	if (filename)
	{
		strcpy(fn,filename);
	}
	else
	{
		int gfrv=os_GetFile(fn,0,fileflags);
		if (gfrv==0)
		{
			CurrDrive=0;
			NullDriveDiscType=NoDisk;
			return true;
		}
		else if (gfrv==-1)
			return false;
	}

	if (!InitDrive_(fn))
	{
		msgboxf("Selected image failed to load",0);
		CurrDrive=0;
		NullDriveDiscType=NoDisk;
		return true;
	}
	else
		return true;
}

void TermDrive()
{
	if (CurrDrive !=0 && CurrDrive->Inited==true)
	{
		//Terminate
		CurrDrive->Inited=false;
		CurrDrive->Term();
		CurrDrive=0;
	}
}


//
//convert our nice toc struct to dc's native one :)

u32 CreateTrackInfo(u32 ctrl,u32 addr,u32 fad)
{
	u8 p[4];
	p[0]=(ctrl<<4)|(addr<<0);
	p[1]=fad>>16;
	p[2]=fad>>8;
	p[3]=fad>>0;

	return *(u32*)p;
}
u32 CreateTrackInfo_se(u32 ctrl,u32 addr,u32 tracknum)
{
	u8 p[4];
	p[0]=(ctrl<<4)|(addr<<0);
	p[1]=tracknum;
	p[2]=0;
	p[3]=0;
	return *(u32*)p;
}

// TOC_FIX: a TOC slot that holds a real track (the readers fill unused ones with
// 0xFFFFFFF / 0xFFFFFFFF sentinels, and the real FADs end below 549300).
static inline bool toc_real(const TocTrackInfo& t) { return t.FAD < 0x01000000; }

void ConvToc(u32* to,TocInfo* from)
{
	if (get_toc_fix_preset() && from->FistTrack >= 1 && from->FistTrack <= 99 &&
	    from->LastTrack >= from->FistTrack && from->LastTrack <= 99 &&
	    toc_real(from->tracks[from->FistTrack-1]))
	{
		// TOC_FIX (Flycast libGDR_GetToc, flycastPS3 3.3d): every entry is
		// sub-Q mode 1 (ADR = 1) -- the readers pass their own ADR through and
		// GDI/MDS store 0 -- and the lead-out is a data entry (CTRL 4, ADR 1);
		// CDI/MDS gave it CTRL 0 ADR 0. Unused slots keep their 0xFF fill.
		const TocTrackInfo& ft = from->tracks[from->FistTrack-1];
		const TocTrackInfo& lt = from->tracks[from->LastTrack-1];
		to[99] =CreateTrackInfo_se(ft.Control & 0xF, 1, from->FistTrack);
		to[100]=CreateTrackInfo_se(lt.Control & 0xF, 1, from->LastTrack);
		to[101]=CreateTrackInfo(4, 1, from->LeadOut.FAD);
		for (int i=0;i<99;i++)
		{
			const TocTrackInfo& t = from->tracks[i];
			to[i] = toc_real(t) ? CreateTrackInfo(t.Control & 0xF, 1, t.FAD)
			                    : CreateTrackInfo(t.Control, t.Addr, t.FAD);
		}
		return;
	}

	to[99]=CreateTrackInfo_se(from->tracks[from->FistTrack-1].Control,from->tracks[from->FistTrack-1].Addr,from->FistTrack);
	to[100]=CreateTrackInfo_se(from->tracks[from->LastTrack-1].Control,from->tracks[from->LastTrack-1].Addr,from->LastTrack);
	to[101]=CreateTrackInfo(from->LeadOut.Control,from->LeadOut.Addr,from->LeadOut.FAD);
	for (int i=0;i<99;i++)
	{
		to[i]=CreateTrackInfo(from->tracks[i].Control,from->tracks[i].Addr,from->tracks[i].FAD);
	}
}

void GetDriveToc(u32* to,DiskArea area)
{
	TocInfo driveTOC;
	CurrDrive->GetToc(&driveTOC,area);
	ConvToc(to,&driveTOC);
}

void GetDriveSessionInfo(u8* to,u8 session)
{
	SessionInfo driveSeS;
	if (CurrDrive && CurrDrive->GetSessionInfo)
		CurrDrive->GetSessionInfo(&driveSeS);

	to[0]=2;//status , will get overwrited anyway
	to[1]=0;//0's

	if (session==0)
	{
		to[2]=driveSeS.SessionCount;//count of sessions
		to[3]=driveSeS.SessionsEndFAD>>16;//fad is sessions end
		to[4]=driveSeS.SessionsEndFAD>>8;
		to[5]=driveSeS.SessionsEndFAD>>0;
	}
	else
	{
		to[2]=driveSeS.SessionStart[session-1];//start track of this session
		to[3]=driveSeS.SessionFAD[session-1]>>16;//fad is session start
		to[4]=driveSeS.SessionFAD[session-1]>>8;
		to[5]=driveSeS.SessionFAD[session-1]>>0;
	}
}

void printtoc(TocInfo* toc,SessionInfo* ses)
{
	printf("Sessions %d\n",ses->SessionCount);
	for (u32 i=0;i<ses->SessionCount;i++)
	{
		printf("Session %d: FAD %d,First Track %d\n",i+1,ses->SessionFAD[i],ses->SessionStart[i]);
		for (u32 t=toc->FistTrack-1;t<=toc->LastTrack;t++)
		{
			if (toc->tracks[t].Session==i+1)
			{
				printf("\tTrack %d : FAD %d CTRL %d ADR %d\n",t+1,toc->tracks[t].FAD,toc->tracks[t].Control,toc->tracks[t].Addr);
			}
		}
	}
	printf("Session END: FAD END %d\n",ses->SessionsEndFAD);
}