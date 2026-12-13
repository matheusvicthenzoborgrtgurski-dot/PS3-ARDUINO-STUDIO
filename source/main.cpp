#include <stdlib.h>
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
            ioKbSetCodeType(port, KB_CODETYPE_ASCII);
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
            ui_set_modifiers(kbData.mkey._KbMkeyU._KbMkeyS.l_ctrl || kbData.mkey._KbMkeyU._KbMkeyS.r_ctrl);
            for (int k=0; k<kbData.nb_keycode; ++k) {
                u16 key = kbData.keycode[k];
                int raw = (key & KB_RAWDAT) != 0;
                int code = raw ? (int)(key & ~KB_RAWDAT) : (int)key;
                if (raw && code == KB_RAWKEY_ESC) {
                    if (!ui_handle_escape()) running = 0;
                    break;
                }
                if (raw && code == KB_RAWKEY_F1)
                    ui_open_settings();
                ui_handle_key(code,raw);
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
