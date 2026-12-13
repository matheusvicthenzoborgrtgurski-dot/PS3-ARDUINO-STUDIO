#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <ppu-types.h>
#include <sys/process.h>
#include <io/pad.h>
#include <io/mouse.h>
#include <io/kb.h>
#include <rsx/rsx.h>
#include <sysutil/sysutil.h>
#include "rsxutil.h"
#include "ui.h"
SYS_PROCESS_PARAM(1001, 0x100000);

static int abnt2DeadKey = 0;
static int abnt2PendingExtra = 0;
static int abnt2Compose(int accent,int cp)
{
    const char *lower = accent==1 ? "aeiou" : accent==2 ? "aeiou" : accent==3 ? "ao" : "aeiou";
    const int acute[]={0x00E1,0x00E9,0x00ED,0x00F3,0x00FA};
    const int grave[]={0x00E0,0x00E8,0x00EC,0x00F2,0x00F9};
    const int tilde[]={0x00E3,0x00F5};
    const int circum[]={0x00E2,0x00EA,0x00EE,0x00F4,0x00FB};
    const int *table=accent==1?acute:accent==2?grave:accent==3?tilde:circum;
    int n=(int)strlen(lower);
    for(int i=0;i<n;++i) if(cp==lower[i]) return table[i];
    for(int i=0;i<n;++i) if(cp==lower[i]-32) return table[i]-32;
    if(accent==3 && cp=='n') return 0x00F1;
    if(accent==3 && cp=='N') return 0x00D1;
    return 0;
}
static int abnt2Translate(u16 key,const KbData *data)
{
    int shift=data->mkey._KbMkeyU._KbMkeyS.l_shift || data->mkey._KbMkeyU._KbMkeyS.r_shift;
    int altgr=data->mkey._KbMkeyU._KbMkeyS.r_alt;
    int cp=0;
    if(key>=0x04 && key<=0x1D) cp=ioKbCnvRawCode(KB_MAPPING_101,data->mkey,data->led,key);
    else if(key>=0x1E && key<=0x27) {
        static const int normal[]={ '1','2','3','4','5','6','7','8','9','0' };
        static const int shifted[]={ '!','@','#','
    } else {
        switch(key) {
            case 0x2D: cp=shift?'_':'-'; break;
            case 0x2E: cp=shift?'+':'='; break;
            case 0x2F: abnt2DeadKey=shift?2:1; return 0; /* acute / grave */
            case 0x30: cp=shift?'{':'['; break;
            case 0x31: cp=shift?'}':']'; break;
            case 0x33: cp=shift?0x00C7:0x00E7; break;
            case 0x34: abnt2DeadKey=shift?4:3; return 0; /* circumflex / tilde */
            case 0x35: cp=shift?'"':'\\''; break;
            case 0x36: cp=shift?'<':','; break;
            case 0x37: cp=shift?'>':'.'; break;
            case 0x38: cp=shift?':':';'; break;
            case 0x87: cp=shift?'?':'/'; break;
            case 0x64: cp=shift?'|':'\\'; break;
            case 0x32: cp=shift?'~':'#'; break;
            case 0x2C: cp=' '; break;
            default:
                if(key>=0x59 && key<=0x63) cp=ioKbCnvRawCode(KB_MAPPING_101,data->mkey,data->led,key);
                break;
        }
    }
    if(altgr && key>=0x14 && key<=0x1D) {
        if(key==0x14) cp='/';       /* AltGr+Q */
        else if(key==0x1A) cp='?';  /* AltGr+W */
    }
    if(abnt2DeadKey && cp) {
        int composed=abnt2Compose(abnt2DeadKey,cp);
        if(composed) cp=composed;
        else if(cp==' ') cp=abnt2DeadKey==1?0x00B4:abnt2DeadKey==2?'\\x60':abnt2DeadKey==3?'~':'^';
        else { abnt2PendingExtra=cp; cp=abnt2DeadKey==1?0x00B4:abnt2DeadKey==2?'\\x60':abnt2DeadKey==3?'~':'^'; }
        abnt2DeadKey=0;
    }
    return cp;
}
static volatile int running = 1;
extern "C" {
static void program_exit_callback()
{
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    if (context) { gcmSetWaitFlip(context); rsxFinish(context, 1); }
}
static void sysutil_exit_callback(u64 status, u64 param, void *usrdata)
{
    (void)param; (void)usrdata;
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}
}
int main(int argc, const char *argv[])
{
    (void)argc; (void)argv;
    void *host_addr = memalign(1024 * 1024, HOST_SIZE);
    if (!host_addr) return 1;
    init_screen(host_addr, HOST_SIZE);
    ioPadInit(7);
    const int mouseReady = (ioMouseInit(1) == 0);
    const int keyboardReady = (ioKbInit(MAX_KB_PORT_NUM) == 0);
    if (keyboardReady) {
        /* Match PS3 AI: configure and clear every supported keyboard port. */
        for (u32 port = 0; port < MAX_KB_PORT_NUM; ++port) {
            ioKbSetReadMode(port, KB_RMODE_INPUTCHAR);
            ioKbSetCodeType(port, KB_CODETYPE_RAW);
            ioKbClearBuf(port);
        }
    }
    if (mouseReady) ioMouseClearBuf(0);
    int mouseX = (int)display_width / 2, mouseY = (int)display_height / 2;
    int mouseButtons = 0, mouseWheel = 0;
    atexit(program_exit_callback);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_exit_callback, NULL);
    ui_init();
    padInfo padinfo; padData paddata;
    mouseInfo mouseInfo; KbInfo kbInfo;
    mouseData mouseData; KbData kbData;
    int mousePort = -1, keyboardPort = -1;
    unsigned int deviceScanFrame = 0;
    while (running) {
        /* USB topology is stable; avoid querying all device slots every frame. */
        if ((deviceScanFrame++ % 30) == 0) {
            mousePort = -1;
            keyboardPort = -1;
            if (mouseReady && ioMouseGetInfo(&mouseInfo) == 0) {
                for (int port=0; port<MAX_MICE; ++port) {
                    if (mouseInfo.status[port] == 1 || mouseInfo.status[port] == 5) {
                        mousePort = port;
                        break;
                    }
                }
            }
            if (keyboardReady && ioKbGetInfo(&kbInfo) == 0) {
                for (int port=0; port<MAX_KB_PORT_NUM; ++port) {
                    if (kbInfo.status[port] == 1) {
                        keyboardPort = port;
                        break;
                    }
                }
            }
        }
        sysUtilCheckCallback();
        ioPadGetInfo(&padinfo);
        int mouseConnected = (mousePort >= 0);
        if (!mouseConnected) mouseButtons = 0;
        if (mouseConnected) {
            /* Consume buffered mouse events like PS3 AI to avoid dropped movement. */
            mouseDataList list;
            if (ioMouseGetDataList((u32)mousePort, &list) == 0) {
                u32 count = list.count;
                if (count > MOUSE_MAX_DATA_LIST) count = MOUSE_MAX_DATA_LIST;
                mouseWheel = 0;
                for (u32 m = 0; m < count; ++m) {
                    struct _mouse_data *motion = &list.list[m];
                    if (!motion->update) continue;
                    mouseX += (int)motion->x_axis * 3;
                    mouseY += (int)motion->y_axis * 3;
                    mouseButtons = motion->buttons;
                    mouseWheel += (int)motion->wheel;
                }
                if (mouseX < 0) mouseX = 0;
                if (mouseY < 0) mouseY = 0;
                if (mouseX > (int)display_width - 14) mouseX = (int)display_width - 14;
                if (mouseY > (int)display_height - 24) mouseY = (int)display_height - 24;
            }
        }
        int keyboardConnectedNow = (keyboardPort >= 0);
        if (keyboardConnectedNow && ioKbRead((u32)keyboardPort, &kbData) == 0) {
            /* Modifier state must be refreshed even on frames with no key events. */
            ui_set_modifiers(kbData.mkey._KbMkeyU._KbMkeyS.l_ctrl || kbData.mkey._KbMkeyU._KbMkeyS.r_ctrl,
                             kbData.mkey._KbMkeyU._KbMkeyS.l_shift || kbData.mkey._KbMkeyU._KbMkeyS.r_shift,
                             kbData.mkey._KbMkeyU._KbMkeyS.r_alt);
            for (int k=0; k<kbData.nb_keycode; ++k) {
                u16 key = kbData.keycode[k];
                int code = (int)(key & ~KB_RAWDAT);
                /* RAW mode preserves USB HID usages; translate printable keys
                   with the ABNT2 layout while keeping navigation keys raw. */
                if (code == KB_RAWKEY_ESC) {
                    if (!ui_handle_escape()) running = 0;
                    break;
                }
                if (code == KB_RAWKEY_F1) ui_open_settings();
                int printable = abnt2Translate((u16)code,&kbData);
                if (printable) ui_handle_key(printable,0);
                else if (!abnt2PendingExtra) ui_handle_key(code,1);
                if (abnt2PendingExtra) { ui_handle_key(abnt2PendingExtra,0); abnt2PendingExtra=0; }
                ui_set_keyboard(1,(int)key);
            }
        }
        /* Stop before starting another render/flip when ESC was pressed. */
        if (!running) break;

        ui_set_keyboard(keyboardConnectedNow, 0);
        ui_set_mouse(mouseX, mouseY, mouseConnected, mouseButtons, mouseWheel);
        for (int i = 0; i < MAX_PADS; ++i) {
            if (!padinfo.status[i]) continue;

            if (ioPadGetData(i, &paddata) == 0) {
                ui_handle_input(paddata.BTN_TRIANGLE,paddata.BTN_LEFT,paddata.BTN_RIGHT,
                                paddata.BTN_UP,paddata.BTN_DOWN,paddata.BTN_L1,
                                paddata.BTN_R1,paddata.BTN_CIRCLE,paddata.BTN_START);
                if (paddata.BTN_CROSS) running = 0;
            }
        }
        if (!running) break;

        setRenderTarget(curr_fb);
        ui_draw();
        flip();
        /* Keep the input/render loop from monopolizing the PPU. */
        usleep(8000);
    }
    ui_shutdown();
    if (keyboardReady) ioKbEnd();
    if (mouseReady) ioMouseEnd();
    return 0;
}
,'%',0x00A8,'&','*','(',')' };
        cp=shift?shifted[key-0x1E]:normal[key-0x1E];
    } else {
        switch(key) {
            case 0x2D: cp=shift?'_':'-'; break;
            case 0x2E: cp=shift?'+':'='; break;
            case 0x2F: abnt2DeadKey=shift?2:1; return 0; /* acute / grave */
            case 0x30: cp=shift?'{':'['; break;
            case 0x31: cp=shift?'}':']'; break;
            case 0x33: cp=shift?0x00C7:0x00E7; break;
            case 0x34: abnt2DeadKey=shift?4:3; return 0; /* circumflex / tilde */
            case 0x35: cp=shift?'"':'\\''; break;
            case 0x36: cp=shift?'<':','; break;
            case 0x37: cp=shift?'>':'.'; break;
            case 0x38: cp=shift?':':';'; break;
            case 0x64: cp=shift?'|':'\\'; break;
            case 0x32: cp=shift?'~':'#'; break;
            case 0x2C: cp=' '; break;
            default:
                if(key>=0x59 && key<=0x63) cp=ioKbCnvRawCode(KB_MAPPING_101,data->mkey,data->led,key);
                break;
        }
    }
    if(altgr && key>=0x14 && key<=0x1D) {
        if(key==0x14) cp='/';       /* AltGr+Q */
        else if(key==0x1A) cp='?';  /* AltGr+W */
    }
    if(abnt2DeadKey && cp) {
        int composed=abnt2Compose(abnt2DeadKey,cp);
        if(composed) cp=composed;
        else if(cp==' ') cp=abnt2DeadKey==1?0x00B4:abnt2DeadKey==2?'\\x60':abnt2DeadKey==3?'~':'^';
        abnt2DeadKey=0;
    }
    return cp;
}
static volatile int running = 1;
extern "C" {
static void program_exit_callback()
{
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    if (context) { gcmSetWaitFlip(context); rsxFinish(context, 1); }
}
static void sysutil_exit_callback(u64 status, u64 param, void *usrdata)
{
    (void)param; (void)usrdata;
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}
}
int main(int argc, const char *argv[])
{
    (void)argc; (void)argv;
    void *host_addr = memalign(1024 * 1024, HOST_SIZE);
    if (!host_addr) return 1;
    init_screen(host_addr, HOST_SIZE);
    ioPadInit(7);
    const int mouseReady = (ioMouseInit(1) == 0);
    const int keyboardReady = (ioKbInit(MAX_KB_PORT_NUM) == 0);
    if (keyboardReady) {
        /* Match PS3 AI: configure and clear every supported keyboard port. */
        for (u32 port = 0; port < MAX_KB_PORT_NUM; ++port) {
            ioKbSetReadMode(port, KB_RMODE_INPUTCHAR);
            ioKbSetCodeType(port, KB_CODETYPE_RAW);
            ioKbClearBuf(port);
        }
    }
    if (mouseReady) ioMouseClearBuf(0);
    int mouseX = (int)display_width / 2, mouseY = (int)display_height / 2;
    int mouseButtons = 0, mouseWheel = 0;
    atexit(program_exit_callback);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_exit_callback, NULL);
    ui_init();
    padInfo padinfo; padData paddata;
    mouseInfo mouseInfo; KbInfo kbInfo;
    mouseData mouseData; KbData kbData;
    int mousePort = -1, keyboardPort = -1;
    unsigned int deviceScanFrame = 0;
    while (running) {
        /* USB topology is stable; avoid querying all device slots every frame. */
        if ((deviceScanFrame++ % 30) == 0) {
            mousePort = -1;
            keyboardPort = -1;
            if (mouseReady && ioMouseGetInfo(&mouseInfo) == 0) {
                for (int port=0; port<MAX_MICE; ++port) {
                    if (mouseInfo.status[port] == 1 || mouseInfo.status[port] == 5) {
                        mousePort = port;
                        break;
                    }
                }
            }
            if (keyboardReady && ioKbGetInfo(&kbInfo) == 0) {
                for (int port=0; port<MAX_KB_PORT_NUM; ++port) {
                    if (kbInfo.status[port] == 1) {
                        keyboardPort = port;
                        break;
                    }
                }
            }
        }
        sysUtilCheckCallback();
        ioPadGetInfo(&padinfo);
        int mouseConnected = (mousePort >= 0);
        if (!mouseConnected) mouseButtons = 0;
        if (mouseConnected) {
            /* Consume buffered mouse events like PS3 AI to avoid dropped movement. */
            mouseDataList list;
            if (ioMouseGetDataList((u32)mousePort, &list) == 0) {
                u32 count = list.count;
                if (count > MOUSE_MAX_DATA_LIST) count = MOUSE_MAX_DATA_LIST;
                mouseWheel = 0;
                for (u32 m = 0; m < count; ++m) {
                    struct _mouse_data *motion = &list.list[m];
                    if (!motion->update) continue;
                    mouseX += (int)motion->x_axis * 3;
                    mouseY += (int)motion->y_axis * 3;
                    mouseButtons = motion->buttons;
                    mouseWheel += (int)motion->wheel;
                }
                if (mouseX < 0) mouseX = 0;
                if (mouseY < 0) mouseY = 0;
                if (mouseX > (int)display_width - 14) mouseX = (int)display_width - 14;
                if (mouseY > (int)display_height - 24) mouseY = (int)display_height - 24;
            }
        }
        int keyboardConnectedNow = (keyboardPort >= 0);
        if (keyboardConnectedNow && ioKbRead((u32)keyboardPort, &kbData) == 0) {
            /* Modifier state must be refreshed even on frames with no key events. */
            ui_set_modifiers(kbData.mkey._KbMkeyU._KbMkeyS.l_ctrl || kbData.mkey._KbMkeyU._KbMkeyS.r_ctrl,
                             kbData.mkey._KbMkeyU._KbMkeyS.l_shift || kbData.mkey._KbMkeyU._KbMkeyS.r_shift,
                             kbData.mkey._KbMkeyU._KbMkeyS.r_alt);
            for (int k=0; k<kbData.nb_keycode; ++k) {
                u16 key = kbData.keycode[k];
                int code = (int)(key & ~KB_RAWDAT);
                /* RAW mode preserves USB HID usages; translate printable keys
                   with the ABNT2 layout while keeping navigation keys raw. */
                if (code == KB_RAWKEY_ESC) {
                    if (!ui_handle_escape()) running = 0;
                    break;
                }
                if (code == KB_RAWKEY_F1) ui_open_settings();
                int printable = abnt2Translate((u16)code,&kbData);
                if (printable) ui_handle_key(printable,0);
                else ui_handle_key(code,1);
                ui_set_keyboard(1,(int)key);
            }
        }
        /* Stop before starting another render/flip when ESC was pressed. */
        if (!running) break;

        ui_set_keyboard(keyboardConnectedNow, 0);
        ui_set_mouse(mouseX, mouseY, mouseConnected, mouseButtons, mouseWheel);
        for (int i = 0; i < MAX_PADS; ++i) {
            if (!padinfo.status[i]) continue;

            if (ioPadGetData(i, &paddata) == 0) {
                ui_handle_input(paddata.BTN_TRIANGLE,paddata.BTN_LEFT,paddata.BTN_RIGHT,
                                paddata.BTN_UP,paddata.BTN_DOWN,paddata.BTN_L1,
                                paddata.BTN_R1,paddata.BTN_CIRCLE,paddata.BTN_START);
                if (paddata.BTN_CROSS) running = 0;
            }
        }
        if (!running) break;

        setRenderTarget(curr_fb);
        ui_draw();
        flip();
        /* Keep the input/render loop from monopolizing the PPU. */
        usleep(8000);
    }
    ui_shutdown();
    if (keyboardReady) ioKbEnd();
    if (mouseReady) ioMouseEnd();
    return 0;
}
