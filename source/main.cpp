#include <stdlib.h>
#include <malloc.h>
#include <unistd.h>
#include <ppu-types.h>
#include <sys/process.h>
#include <io/pad.h>\n#include <io/mouse.h>\n#include <io/kb.h>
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
    ioPadInit(7);\n    const int mouseReady = (ioMouseInit(1) == 0);\n    const int keyboardReady = (ioKbInit(1) == 0);\n    if (keyboardReady) {\n        ioKbSetReadMode(0, KB_RMODE_INPUTCHAR);\n        ioKbSetCodeType(0, KB_CODETYPE_ASCII);\n    }\n    int mouseX = (int)display_width / 2, mouseY = (int)display_height / 2;
    atexit(program_exit_callback);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_exit_callback, NULL);
    ui_init();
    padInfo padinfo; padData paddata;\n    MouseInfo mouseInfo; KbInfo kbInfo;\n    MouseData mouseData; KbData kbData;
    while (running) {
        sysUtilCheckCallback();
        ioPadGetInfo(&padinfo);\n        int mouseConnected = 0;\n        if (mouseReady && ioMouseGetInfo(&mouseInfo) == 0 && mouseInfo.connected > 0) {\n            mouseConnected = 1;\n            if (ioMouseGetData(0, &mouseData) == 0 && mouseData.update) {\n                mouseX += (int)mouseData.x_axis * 2;\n                mouseY += (int)mouseData.y_axis * 2;\n                if (mouseX < 0) mouseX = 0;\n                if (mouseY < 0) mouseY = 0;\n                if (mouseX > (int)display_width - 14) mouseX = (int)display_width - 14;\n                if (mouseY > (int)display_height - 24) mouseY = (int)display_height - 24;\n            }\n        }\n        int keyboardConnectedNow = 0;\n        if (keyboardReady && ioKbGetInfo(&kbInfo) == 0 && kbInfo.connected > 0) {\n            keyboardConnectedNow = 1;\n            if (kbInfo.status[0] && ioKbRead(0, &kbData) == 0) {\n                for (int k=0; k<kbData.nb_keycode; ++k) ui_set_keyboard(1, (int)kbData.keycode[k]);\n            }\n        }\n        ui_set_keyboard(keyboardConnectedNow, 0);\n        ui_set_mouse(mouseX, mouseY, mouseConnected);
        for (int i = 0; i < MAX_PADS; ++i) {
            if (!padinfo.status[i]) continue;

            if (ioPadGetData(i, &paddata) == 0) {
                ui_handle_input(paddata.BTN_TRIANGLE,paddata.BTN_LEFT,paddata.BTN_RIGHT,
                                paddata.BTN_UP,paddata.BTN_DOWN,paddata.BTN_L1,
                                paddata.BTN_R1,paddata.BTN_CIRCLE);
                if (paddata.BTN_CROSS) running = 0;
            }
        }
        setRenderTarget(curr_fb);
        ui_draw();
        flip();
    }
    ui_shutdown();\n    if (keyboardReady) ioKbEnd();\n    if (mouseReady) ioMouseEnd();
    return 0;
}
