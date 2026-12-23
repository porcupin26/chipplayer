// ChipPlayer's own: how the chips describe themselves and what they want to know at the start. The layout follows what
// the chips' tables in cores/ fill in.
#pragma once
#include "snddef.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef UINT8 DEV_ID;
struct DevDef;
struct DevDecl;

typedef struct {
    UINT32 emuCore;
    UINT8 srMode, flags;
    UINT32 clock, smplRate;
} DEV_GEN_CFG;
enum { DEVRI_SRMODE_NATIVE, DEVRI_SRMODE_CUSTOM, DEVRI_SRMODE_HIGHEST };

typedef struct {
    DEV_DATA* dataPtr;
    UINT32 sampleRate;                  // of what Update makes
    const struct DevDef* devDef;
} DEV_INFO;
typedef struct { UINT32 devCount; DEV_ID devIDs[1]; } DEVLINK_IDS;

typedef void (*DEVCB_SRATE_CHG)(void* param, UINT32 rate);
typedef void (*DEVCB_LOG)(void* param, void* source, UINT8 level, const char* message);
typedef UINT8 (*DEVFUNC_START)(const DEV_GEN_CFG*, DEV_INFO*);
typedef void (*DEVFUNC_CTRL)(void*);
typedef void (*DEVFUNC_UPDATE)(void*, UINT32 samples, DEV_SMPL** outputs);
typedef void (*DEVFUNC_OPTMASK)(void*, UINT32);
typedef void (*DEVFUNC_PANALL)(void*, const INT16*);
typedef void (*DEVFUNC_SRCCB)(void*, DEVCB_SRATE_CHG, void* param);
typedef void (*DEVFUNC_SETLOGCB)(void*, DEVCB_LOG, void* param);
typedef UINT8 (*DEVFUNC_LINKDEV)(void*, UINT8, const DEV_INFO*);

// Ways to reach a chip
enum { RWF_WRITE = 0, RWF_READ = 1, RWF_QUICKWRITE = 2, RWF_REGISTER = 0, RWF_MEMORY = 0x10, RWF_CLOCK = 0x80, RWF_SRATE = 0x82, RWF_CHN_MUTE = 0x90 };
enum { DEVRW_VALUE = 0, DEVRW_ALL = 1, DEVRW_A8D8 = 0x11, DEVRW_A8D16 = 0x12, DEVRW_A16D8 = 0x21, DEVRW_A16D16 = 0x22, DEVRW_BLOCK = 0x80, DEVRW_MEMSIZE = 0x81 };
typedef struct { UINT8 funcType, rwType; UINT16 user; void* funcPtr; } DEVDEF_RWFUNC;
typedef UINT8 (*DEVFUNC_READ_A8D8)(void*, UINT8);
typedef void (*DEVFUNC_WRITE_A8D8)(void*, UINT8, UINT8);
typedef void (*DEVFUNC_WRITE_A16D8)(void*, UINT16, UINT8);
typedef void (*DEVFUNC_WRITE_MEMSIZE)(void*, UINT32);
typedef void (*DEVFUNC_WRITE_BLOCK)(void*, UINT32 offset, UINT32 length, const UINT8*);

typedef struct DevDef {
    const char *name, *author;
    UINT32 coreID;
    DEVFUNC_START Start;
    DEVFUNC_CTRL Stop, Reset;
    DEVFUNC_UPDATE Update;
    DEVFUNC_OPTMASK SetOptionBits, SetMuteMask;
    DEVFUNC_PANALL SetPanning;
    DEVFUNC_SRCCB SetSRateChgCB;
    DEVFUNC_SETLOGCB SetLogCB;
    DEVFUNC_LINKDEV LinkDevice;
    const DEVDEF_RWFUNC* rwFuncs;       // up to one without a function
} DEV_DEF;
typedef struct DevDecl {
    DEV_ID deviceID;
    const char* (*name)(const DEV_GEN_CFG*);
    UINT16 (*channelCount)(const DEV_GEN_CFG*);
    const char** (*channelNames)(const DEV_GEN_CFG*);
    const DEVLINK_IDS* (*linkDevIDs)(const DEV_GEN_CFG*);
    const DEV_DEF* cores[3];
} DEV_DECL;

enum { DEVLOG_OFF, DEVLOG_ERROR, DEVLOG_WARN, DEVLOG_INFO, DEVLOG_DEBUG, DEVLOG_TRACE };
#ifdef __cplusplus
}
#endif
