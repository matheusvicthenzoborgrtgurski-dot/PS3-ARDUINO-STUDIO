#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ppu-types.h>
#include <ft2build.h>
#include <io/kb.h>
#include FT_FREETYPE_H

#include "rsxutil.h"
#include "ui.h"

/* Assets are embedded into the SELF by the CI-generated assembly file.
   This avoids depending on PS3 VFS mount paths at runtime. */
extern "C" {
extern const unsigned char ps3_inter_regular_start[], ps3_inter_regular_end[];
extern const unsigned char ps3_inter_medium_start[], ps3_inter_medium_end[];
extern const unsigned char ps3_inter_semibold_start[], ps3_inter_semibold_end[];
extern const unsigned char ps3_go_mono_start[], ps3_go_mono_end[];
extern const unsigned char ps3_icon_files_start[], ps3_icon_files_end[];
extern const unsigned char ps3_icon_boards_start[], ps3_icon_boards_end[];
extern const unsigned char ps3_icon_libraries_start[], ps3_icon_libraries_end[];
extern const unsigned char ps3_icon_search_start[], ps3_icon_search_end[];
extern const unsigned char ps3_icon_debug_start[], ps3_icon_debug_end[];
extern const unsigned char ps3_icon_serial_start[], ps3_icon_serial_end[];
extern const unsigned char ps3_icon_settings_start[], ps3_icon_settings_end[];
extern const unsigned char ps3_icon_verify_start[], ps3_icon_verify_end[];
extern const unsigned char ps3_icon_upload_start[], ps3_icon_upload_end[];
extern const unsigned char ps3_icon_folder_start[], ps3_icon_folder_end[];
extern const unsigned char ps3_icon_new_file_start[], ps3_icon_new_file_end[];
}

static int mouseX = 640, mouseY = 360, mouseVisible = 0;
static int mouseButtons = 0, previousMouseButtons = 0;
static int keyboardConnected = 0;
static void editorHandleMouse(int logicalX,int logicalY,int buttons);
static int settingsOpen = 0;

static int editorScrollLine = 0;
static void editorEnsureCursorVisible(void);
static unsigned int dirtyFramebuffers = 3;
static unsigned int editorDirtyFramebuffers = 0;
static unsigned int editorFullDirty = 3;
static unsigned int editorDirtyLines[2] = {0,0};
static void invalidateDisplay(void) { dirtyFramebuffers = 3; }
static void invalidateEditor(void) { editorFullDirty = 3; editorDirtyFramebuffers = 3; }
static void invalidateEditorLine(int line)
{
    if(line<editorScrollLine || line>=editorScrollLine+18) { invalidateEditor(); return; }
    unsigned int bit=1u<<(line-editorScrollLine);
    editorDirtyLines[0]|=bit; editorDirtyLines[1]|=bit;
    editorDirtyFramebuffers=3;
}

void ui_set_keyboard(int connected, int keyCode)
{
    (void)keyCode;
    if (keyboardConnected != connected) invalidateDisplay();
    keyboardConnected = connected;
}

extern u32 *color_buffer[2];

static FT_Library ft = 0;
static FT_Face regularFace = 0;
static FT_Face mediumFace = 0;
static FT_Face semiFace = 0;
static FT_Face monoFace = 0;
static int fontsReady = 0;
static int fontInterLoaded = 0;

static float viewScale = 0.90f;
static int viewOffsetX = 0, viewOffsetY = 0;
static int calibrationOpen = 0, calibrationItem = 0;

/* Initial editor engine: fixed-size buffer to avoid frame-time allocations. */
static char editorBuffer[4096] =
    "// PS3 Arduino Studio\n\nvoid setup() {\n"
    "  Serial.begin(9600);\n"
    "  pinMode(LED_BUILTIN, OUTPUT);\n"
    "}\n\nvoid loop() {\n"
    "  digitalWrite(LED_BUILTIN, HIGH);\n"
    "  delay(500);\n"
    "  digitalWrite(LED_BUILTIN, LOW);\n"
    "  delay(500);\n"
    "}\n";
static int editorLength = 0;
static int editorCursor = 0;
static int editorSelectionStart = -1, editorSelectionEnd = -1;
static void editorClearSelection(void);
#define EDITOR_HISTORY_LIMIT 12
struct EditorSnapshot { char text[4096]; int length; int cursor; };
static EditorSnapshot editorUndoHistory[EDITOR_HISTORY_LIMIT];
static EditorSnapshot editorRedoHistory[EDITOR_HISTORY_LIMIT];
static int editorUndoCount=0, editorRedoCount=0;
static int editorFontSize=14;
static int editorDialogMode=0; /* 0 none, 1 find, 2 replace, 3 go-to-line */
static int editorDialogFocus=0;
static char editorFindText[64]={0}, editorReplaceText[64]={0}, editorLineText[16]={0};
static char editorClipboard[4096]={0};
static int editorLastFind=-1;
static void editorCapture(EditorSnapshot *snap)
{
    memcpy(snap->text,editorBuffer,(size_t)editorLength+1);
    snap->length=editorLength; snap->cursor=editorCursor;
}
static void editorRestore(const EditorSnapshot *snap)
{
    memcpy(editorBuffer,snap->text,(size_t)snap->length+1);
    editorLength=snap->length; editorCursor=snap->cursor;
    editorClearSelection(); editorEnsureCursorVisible(); invalidateEditor();
}
static void editorPush(EditorSnapshot *history,int *count)
{
    if(*count>=EDITOR_HISTORY_LIMIT) {
        memmove(history,history+1,sizeof(EditorSnapshot)*(EDITOR_HISTORY_LIMIT-1));
        *count=EDITOR_HISTORY_LIMIT-1;
    }
    editorCapture(&history[*count]);
    ++*count;
}
static void editorSaveUndo(void)
{
    editorPush(editorUndoHistory,&editorUndoCount);
    editorRedoCount=0;
}
static void editorUndo(void)
{
    if(!editorUndoCount) return;
    editorPush(editorRedoHistory,&editorRedoCount);
    EditorSnapshot snap=editorUndoHistory[--editorUndoCount];
    editorRestore(&snap);
}
static void editorRedo(void)
{
    if(!editorRedoCount) return;
    editorPush(editorUndoHistory,&editorUndoCount);
    EditorSnapshot snap=editorRedoHistory[--editorRedoCount];
    editorRestore(&snap);
}
static void editorClearSelection(void)
{
    editorSelectionStart=-1; editorSelectionEnd=-1;
}
static int editorHasSelection(void)
{
    return editorSelectionStart>=0 && editorSelectionEnd>editorSelectionStart;
}
static void editorDeleteSelection(void)
{
    if(!editorHasSelection()) return;
    int a=editorSelectionStart, b=editorSelectionEnd;
    memmove(editorBuffer+a,editorBuffer+b,(size_t)(editorLength-b+1));
    editorLength-=b-a; editorCursor=a; editorClearSelection(); invalidateEditor();
}

static int editorLineOf(int pos)
{
    int line=0;
    if(pos<0) pos=0;
    if(pos>editorLength) pos=editorLength;
    for(int i=0;i<pos;++i) if(editorBuffer[i]=='\n') ++line;
    return line;
}
static int editorLineStart(int pos)
{
    if(pos<0) pos=0;
    if(pos>editorLength) pos=editorLength;
    while(pos>0 && editorBuffer[pos-1]!='\n') --pos;
    return pos;
}
static int editorLineEnd(int pos)
{
    if(pos<0) pos=0;
    if(pos>editorLength) pos=editorLength;
    while(pos<editorLength && editorBuffer[pos]!='\n') ++pos;
    return pos;
}
static int utf8Bytes(unsigned char c) { return c<0x80?1:((c&0xE0)==0xC0?2:((c&0xF0)==0xE0?3:((c&0xF8)==0xF0?4:1))); }
static int utf8Next(const char *s,int p,int end) { if(p>=end)return end; int n=utf8Bytes((unsigned char)s[p]); if(p+n>end)n=end-p; return p+n; }
static int utf8Prev(const char *s,int p) { if(p<=0)return 0; --p; while(p>0 && (((unsigned char)s[p]&0xC0)==0x80))--p; return p; }
static int utf8Count(const char *s,int a,int b) { int n=0; if(a<0)a=0; if(b<a)b=a; while(a<b){a=utf8Next(s,a,b);++n;} return n; }
static int utf8OffsetForColumn(const char *s,int a,int b,int column) { int n=0; while(a<b && n<column){a=utf8Next(s,a,b);++n;} return a; }
static int utf8Encode(int cp,char out[4]) {
    if(cp<0x80){out[0]=(char)cp;return 1;}
    if(cp<0x800){out[0]=(char)(0xC0|(cp>>6));out[1]=(char)(0x80|(cp&63));return 2;}
    if(cp<0x10000){out[0]=(char)(0xE0|(cp>>12));out[1]=(char)(0x80|((cp>>6)&63));out[2]=(char)(0x80|(cp&63));return 3;}
    if(cp<=0x10FFFF){out[0]=(char)(0xF0|(cp>>18));out[1]=(char)(0x80|((cp>>12)&63));out[2]=(char)(0x80|((cp>>6)&63));out[3]=(char)(0x80|(cp&63));return 4;}
    return 0;
}
static void editorInsertCodepoint(int cp) {
    char bytes[4]; int n=utf8Encode(cp,bytes); if(n<=0)return;
    int selected=editorHasSelection(), removeCount=selected?editorSelectionEnd-editorSelectionStart:0;
    if(editorLength-removeCount+n >= (int)sizeof(editorBuffer))return;
    editorSaveUndo(); if(selected)editorDeleteSelection();
    int oldLine=editorLineOf(editorCursor);
    memmove(editorBuffer+editorCursor+n,editorBuffer+editorCursor,(size_t)(editorLength-editorCursor+1));
    memcpy(editorBuffer+editorCursor,bytes,(size_t)n); editorCursor+=n; editorLength+=n;
    editorClearSelection(); if(selected)invalidateEditor(); else invalidateEditorLine(oldLine);
}
static void editorInsertNewline(void)
{
    int lineStart=editorLineStart(editorCursor);
    int indent=0;
    while(lineStart+indent<editorLength &&
          (editorBuffer[lineStart+indent]==' ' || editorBuffer[lineStart+indent]=='\t'))
        ++indent;
    int previous=editorCursor-1;
    while(previous>=lineStart && (editorBuffer[previous]==' ' || editorBuffer[previous]=='\t')) --previous;
    int extra=(previous>=lineStart && editorBuffer[previous]=='{')?4:0;
    int selected=editorHasSelection();
    int removeCount=selected?editorSelectionEnd-editorSelectionStart:0;
    int insertCount=1+indent+extra;
    if(editorLength-removeCount+insertCount >= (int)sizeof(editorBuffer)) return;
    editorSaveUndo();
    if(selected) editorDeleteSelection();
    memmove(editorBuffer+editorCursor+insertCount,editorBuffer+editorCursor,
            (size_t)(editorLength-editorCursor+1));
    editorBuffer[editorCursor++]='\n'; ++editorLength;
    for(int i=0;i<indent+extra;++i) {
        editorBuffer[editorCursor++]=' '; ++editorLength;
    }
    editorClearSelection(); invalidateEditor();
}
static void editorCopy(void)
{
    if(!editorHasSelection()) return;
    int n=editorSelectionEnd-editorSelectionStart;
    if(n>=(int)sizeof(editorClipboard)) n=(int)sizeof(editorClipboard)-1;
    memcpy(editorClipboard,editorBuffer+editorSelectionStart,(size_t)n); editorClipboard[n]=0;
}
static void editorCut(void)
{
    if(!editorHasSelection()) return;
    editorCopy(); editorSaveUndo(); editorDeleteSelection();
}
static void editorPaste(void)
{
    int n=(int)strlen(editorClipboard); if(n<=0) return;
    int selected=editorHasSelection();
    int removeCount=selected?editorSelectionEnd-editorSelectionStart:0;
    if(editorLength-removeCount+n >= (int)sizeof(editorBuffer)) return;
    editorSaveUndo(); if(selected) editorDeleteSelection();
    int oldLine=editorLineOf(editorCursor);
    memmove(editorBuffer+editorCursor+n,editorBuffer+editorCursor,(size_t)(editorLength-editorCursor+1));
    memcpy(editorBuffer+editorCursor,editorClipboard,(size_t)n);
    editorCursor+=n; editorLength+=n; editorClearSelection();
    if(memchr(editorClipboard,'\n',(size_t)n)) invalidateEditor(); else invalidateEditorLine(oldLine);
}
static void editorInsertSpaces(int count)
{
    if(count<=0) return;
    int selected=editorHasSelection();
    int removeCount=selected?editorSelectionEnd-editorSelectionStart:0;
    if(editorLength-removeCount+count >= (int)sizeof(editorBuffer)) return;
    editorSaveUndo();
    if(selected) editorDeleteSelection();
    int oldLine=editorLineOf(editorCursor);
    memmove(editorBuffer+editorCursor+count,editorBuffer+editorCursor,(size_t)(editorLength-editorCursor+1));
    for(int i=0;i<count;++i) editorBuffer[editorCursor++]=' ';
    editorLength+=count; editorClearSelection();
    if(selected) invalidateEditor(); else invalidateEditorLine(oldLine);
}
static void editorBackspace(void)
{
    if(editorHasSelection()) { editorSaveUndo(); editorDeleteSelection(); return; }
    if(editorCursor<=0) return;
    editorSaveUndo(); editorClearSelection();
    int oldLine=editorLineOf(editorCursor);
    int previous=utf8Prev(editorBuffer,editorCursor);
    int joinsLines=(editorBuffer[previous]=='\n');
    memmove(editorBuffer+previous,editorBuffer+editorCursor,(size_t)(editorLength-editorCursor+1));
    editorLength-=editorCursor-previous; editorCursor=previous;
    if(joinsLines) invalidateEditor(); else invalidateEditorLine(oldLine);
}
static void editorDelete(void)
{
    if(editorHasSelection()) { editorSaveUndo(); editorDeleteSelection(); return; }
    if(editorCursor>=editorLength) return;
    editorSaveUndo(); editorClearSelection();
    int oldLine=editorLineOf(editorCursor);
    int next=utf8Next(editorBuffer,editorCursor,editorLength);
    int splitsLines=(editorBuffer[editorCursor]=='\n');
    memmove(editorBuffer+editorCursor,editorBuffer+next,(size_t)(editorLength-next+1));
    editorLength-=next-editorCursor;
    if(splitsLines) invalidateEditor(); else invalidateEditorLine(oldLine);
}
static void editorMoveVertical(int direction)
{
    int oldLine=editorLineOf(editorCursor);
    int oldScroll=editorScrollLine;
    int start=editorLineStart(editorCursor);
    int column=utf8Count(editorBuffer,start,editorCursor);
    if(direction<0) {
        if(start==0) return;
        int prevEnd=start-1;
        int prevStart=editorLineStart(prevEnd);
        int prevLen=utf8Count(editorBuffer,prevStart,prevEnd);
        editorCursor=utf8OffsetForColumn(editorBuffer,prevStart,prevEnd,column<prevLen?column:prevLen);
    } else {
        int end=editorLineEnd(editorCursor);
        if(end>=editorLength) return;
        int nextStart=end+1;
        int nextEnd=editorLineEnd(nextStart);
        int nextLen=utf8Count(editorBuffer,nextStart,nextEnd);
        editorCursor=utf8OffsetForColumn(editorBuffer,nextStart,nextEnd,column<nextLen?column:nextLen);
    }
    editorEnsureCursorVisible();
    if(oldScroll!=editorScrollLine) invalidateEditor();
    else { invalidateEditorLine(oldLine); invalidateEditorLine(editorLineOf(editorCursor)); }
}
static void editorEnsureCursorVisible(void)
{
    int line=editorLineOf(editorCursor);
    if(line<editorScrollLine) editorScrollLine=line;
    if(line>=editorScrollLine+15) editorScrollLine=line-14;
    if(editorScrollLine<0) editorScrollLine=0;
}
static int editorMouseDragActive=0;
static int editorMouseAnchor=0;

static int editorPositionAtMouse(int logicalX,int logicalY)
{
    const int h=(int)display_height, scale=h>=1000?2:1;
    const int codeTop=142*scale, lineH=24*scale, codeX=340*scale;
    int visible=(logicalY-codeTop)/lineH;
    if(visible<0) visible=0;
    if(visible>17) visible=17;
    int targetLine=editorScrollLine+visible;
    int pos=0,line=0;
    while(pos<editorLength && line<targetLine)
        if(editorBuffer[pos++]=='\n') ++line;
    int end=pos;
    while(end<editorLength && editorBuffer[end]!='\n') ++end;
    int charW=(editorFontSize*9+7)/14; if(charW<6) charW=6;
    int column=(logicalX-codeX)/(charW*scale);
    if(column<0) column=0;
    int columns=utf8Count(editorBuffer,pos,end); if(column>columns)column=columns;
    return utf8OffsetForColumn(editorBuffer,pos,end,column);
}

static void editorInvalidateVisibleRange(int a,int b)
{
    if(a<0) a=0;
    if(b<0) b=0;
    if(a>b) { int t=a; a=b; b=t; }
    int first=editorLineOf(a), last=editorLineOf(b);
    if(first<editorScrollLine) first=editorScrollLine;
    if(last>=editorScrollLine+18) last=editorScrollLine+17;
    for(int line=first;line<=last;++line)
        invalidateEditorLine(line);
}

static void editorHandleMouse(int logicalX,int logicalY,int buttons)
{
    if(settingsOpen || calibrationOpen || editorDialogMode) { editorMouseDragActive=0; return; }
    const int h=(int)display_height, scale=h>=1000?2:1;
    const int codeTop=142*scale;
    const int codeX=340*scale;
    const int consoleY=h-25*scale-150*scale;
    const int editorRight=(int)display_width;
    int inside=(logicalX>=codeX && logicalX<editorRight &&
                logicalY>=codeTop && logicalY<consoleY);
    int down=(buttons&1)!=0;
    int pressed=down && !(previousMouseButtons&1);
    int released=!down && (previousMouseButtons&1);

    if(pressed && inside) {
        editorMouseDragActive=1;
        editorMouseAnchor=editorPositionAtMouse(logicalX,logicalY);
        editorCursor=editorMouseAnchor;
        editorClearSelection();
        invalidateEditorLine(editorLineOf(editorCursor));
    } else if(down && editorMouseDragActive) {
        int oldA=editorSelectionStart, oldB=editorSelectionEnd;
        int oldCursor=editorCursor;
        int clampedX=logicalX;
        int clampedY=logicalY;
        if(clampedX<codeX) clampedX=codeX;
        if(clampedX>=editorRight) clampedX=editorRight-1;
        if(clampedY<codeTop) clampedY=codeTop;
        if(clampedY>=consoleY) clampedY=consoleY-1;
        editorCursor=editorPositionAtMouse(clampedX,clampedY);
        if(editorCursor<editorMouseAnchor) {
            editorSelectionStart=editorCursor; editorSelectionEnd=editorMouseAnchor;
        } else {
            editorSelectionStart=editorMouseAnchor; editorSelectionEnd=editorCursor;
        }
        if(oldA!=editorSelectionStart || oldB!=editorSelectionEnd || oldCursor!=editorCursor) {
            if(oldA>=0 && oldB>oldA) editorInvalidateVisibleRange(oldA,oldB);
            editorInvalidateVisibleRange(editorSelectionStart,editorSelectionEnd);
            if(oldCursor!=editorCursor) {
                editorInvalidateVisibleRange(oldCursor,oldCursor);
                editorInvalidateVisibleRange(editorCursor,editorCursor);
            }
        }
    }
    if(released) editorMouseDragActive=0;
}

static int editorFindNext(void)
{
    int n=(int)strlen(editorFindText);
    if(n<=0 || n>editorLength) return 0;
    int start=editorCursor;
    for(int pass=0;pass<2;++pass) {
        int from=pass?0:start;
        int to=pass?start:editorLength-n;
        for(int i=from;i<=to;++i) if(!memcmp(editorBuffer+i,editorFindText,(size_t)n)) {
            editorSelectionStart=i; editorSelectionEnd=i+n; editorCursor=i+n;
            editorEnsureCursorVisible(); invalidateEditor(); editorLastFind=i; return 1;
        }
    }
    return 0;
}
static int editorReplaceAll(void)
{
    int findLen=(int)strlen(editorFindText), replaceLen=(int)strlen(editorReplaceText);
    if(findLen<=0) return 0;
    char output[4096]; int in=0,out=0,replaced=0;
    while(in<editorLength) {
        if(in+findLen<=editorLength && !memcmp(editorBuffer+in,editorFindText,(size_t)findLen)) {
            if(out+replaceLen >= (int)sizeof(output)) return -1;
            memcpy(output+out,editorReplaceText,(size_t)replaceLen); out+=replaceLen; in+=findLen; ++replaced;
        } else {
            if(out+1 >= (int)sizeof(output)) return -1;
            output[out++]=editorBuffer[in++];
        }
    }
    if(!replaced) return 0;
    output[out]=0; editorSaveUndo(); memcpy(editorBuffer,output,(size_t)out+1);
    editorLength=out; editorCursor=0; editorClearSelection(); editorScrollLine=0; invalidateEditor();
    return replaced;
}
static void editorGoToLine(void)
{
    int target=atoi(editorLineText); if(target<1) target=1;
    int pos=0,line=1;
    while(pos<editorLength && line<target) if(editorBuffer[pos++]=='\n') ++line;
    editorCursor=pos; editorClearSelection(); editorEnsureCursorVisible(); invalidateEditor();
}
static void editorDialogOpen(int mode)
{
    editorDialogMode=mode; editorDialogFocus=0;
    if(mode==3) editorLineText[0]=0;
    invalidateDisplay();
}
static void editorDialogClose(void) { editorDialogMode=0; invalidateDisplay(); }
static int keyboardCtrlDown=0, keyboardShiftDown=0, keyboardAltGrDown=0;
static int editorShiftAnchor=-1;
void ui_set_modifiers(int ctrlDown,int shiftDown,int altGrDown) { keyboardCtrlDown=ctrlDown!=0; keyboardShiftDown=shiftDown!=0; keyboardAltGrDown=altGrDown!=0; }

static void editorFinishShiftMove(int anchor)
{
    if(keyboardShiftDown) {
        if(editorShiftAnchor<0) editorShiftAnchor=anchor;
        if(editorCursor<editorShiftAnchor) { editorSelectionStart=editorCursor; editorSelectionEnd=editorShiftAnchor; }
        else if(editorCursor>editorShiftAnchor) { editorSelectionStart=editorShiftAnchor; editorSelectionEnd=editorCursor; }
        else editorClearSelection();
    } else {
        editorShiftAnchor=-1;
        editorClearSelection();
    }
    invalidateEditor();
}
static void editorMoveHorizontalKey(int direction)
{
    if(!keyboardShiftDown && editorHasSelection()) {
        editorCursor=direction<0?editorSelectionStart:editorSelectionEnd;
        editorShiftAnchor=-1; editorClearSelection(); invalidateEditor(); return;
    }
    int anchor=editorCursor;
    if(keyboardShiftDown && editorShiftAnchor>=0) anchor=editorShiftAnchor;
    if(direction<0 && editorCursor>0) editorCursor=utf8Prev(editorBuffer,editorCursor);
    else if(direction>0 && editorCursor<editorLength) editorCursor=utf8Next(editorBuffer,editorCursor,editorLength);
    editorFinishShiftMove(anchor);
}
static void editorMoveVerticalKey(int direction)
{
    int anchor=editorCursor;
    if(keyboardShiftDown && editorShiftAnchor>=0) anchor=editorShiftAnchor;
    if(!keyboardShiftDown) { editorShiftAnchor=-1; editorClearSelection(); }
    editorMoveVertical(direction);
    editorFinishShiftMove(anchor);
}
static void editorMoveHomeEndKey(int toEnd)
{
    int anchor=editorCursor;
    if(keyboardShiftDown && editorShiftAnchor>=0) anchor=editorShiftAnchor;
    if(!keyboardShiftDown) { editorShiftAnchor=-1; editorClearSelection(); }
    if(keyboardCtrlDown) editorCursor=toEnd?editorLength:0;
    else editorCursor=toEnd?editorLineEnd(editorCursor):editorLineStart(editorCursor);
    editorEnsureCursorVisible();
    editorFinishShiftMove(anchor);
}

static void handleEditorKey(int code,int raw)
{
    if(editorDialogMode) {
        char *field=editorDialogMode==3?editorLineText:(editorDialogFocus?editorReplaceText:editorFindText);
        int cap=editorDialogMode==3?16:64;
        if(raw) {
            if(code==KB_RAWKEY_ESC) { editorDialogClose(); return; }
            if(code==KB_RAWKEY_ENTER) {
                if(editorDialogMode==1) { editorFindNext(); editorDialogClose(); }
                else if(editorDialogMode==2) { if(editorDialogFocus==0) editorDialogFocus=1; else { editorReplaceAll(); editorDialogClose(); } invalidateDisplay(); }
                else { editorGoToLine(); editorDialogClose(); }
                return;
            }
            if(code==KB_RAWKEY_TAB && editorDialogMode==2) { editorDialogFocus=1-editorDialogFocus; invalidateDisplay(); return; }
            if(code==KB_RAWKEY_BS || code==KB_RAWKEY_DELETE) { int n=(int)strlen(field); if(n>0) field[utf8Prev(field,n)]=0; invalidateDisplay(); return; }
            return;
        }
        if(code=='\r' || code=='\n') {
            if(editorDialogMode==1) { editorFindNext(); editorDialogClose(); }
            else if(editorDialogMode==2) { if(editorDialogFocus==0) editorDialogFocus=1; else { editorReplaceAll(); editorDialogClose(); } invalidateDisplay(); }
            else { editorGoToLine(); editorDialogClose(); }
            return;
        }
        if(code=='\t' && editorDialogMode==2) { editorDialogFocus=1-editorDialogFocus; invalidateDisplay(); return; }
        if((code=='\b'||code==127)) { int n=(int)strlen(field); if(n>0) field[utf8Prev(field,n)]=0; invalidateDisplay(); return; }
        if(code>=32 && code<=0x10FFFF) { char bytes[4]; int add=utf8Encode(code,bytes), n=(int)strlen(field); if(add>0 && n+add<cap) { memcpy(field+n,bytes,(size_t)add); field[n+add]=0; invalidateDisplay(); } }
        return;
    }
    if(settingsOpen || calibrationOpen) return;
    /* In ASCII mode PSL1GHT reports the character and modifier state separately. */
    if((keyboardCtrlDown && (code=='a' || code=='A')) || (!raw && code==1)) {
        editorSelectionStart=0; editorSelectionEnd=editorLength;
        editorCursor=editorLength; invalidateEditor(); return;
    }
    if((keyboardCtrlDown && (code=='z' || code=='Z')) || (!raw && code==26)) {
        editorUndo(); return;
    }
    if(keyboardCtrlDown && (code=='y' || code=='Y')) { editorRedo(); return; }
    if(keyboardCtrlDown && (code=='c' || code=='C')) { editorCopy(); return; }
    if(keyboardCtrlDown && (code=='x' || code=='X')) { editorCut(); return; }
    if(keyboardCtrlDown && (code=='v' || code=='V')) { editorPaste(); return; }
    if(keyboardCtrlDown && (code=='f' || code=='F')) { editorDialogOpen(1); return; }
    if(keyboardCtrlDown && (code=='h' || code=='H')) { editorDialogOpen(2); return; }
    if(keyboardCtrlDown && (code=='g' || code=='G')) { editorDialogOpen(3); return; }
    if(keyboardCtrlDown && (code=='+' || code=='=')) { if(editorFontSize<22) ++editorFontSize; invalidateEditor(); return; }
    if(keyboardCtrlDown && (code=='-' || code=='_')) { if(editorFontSize>10) --editorFontSize; invalidateEditor(); return; }
    if(raw) {
        switch(code) {
            case KB_RAWKEY_LEFT_ARROW: editorMoveHorizontalKey(-1); return;
            case KB_RAWKEY_RIGHT_ARROW: editorMoveHorizontalKey(1); return;
            case KB_RAWKEY_UP_ARROW: editorMoveVerticalKey(-1); return;
            case KB_RAWKEY_DOWN_ARROW: editorMoveVerticalKey(1); return;
            case KB_RAWKEY_HOME: editorMoveHomeEndKey(0); return;
            case KB_RAWKEY_END: editorMoveHomeEndKey(1); return;
            case KB_RAWKEY_PAGE_UP: for(int i=0;i<10;++i) editorMoveVertical(-1); return;
            case KB_RAWKEY_PAGE_DOWN: for(int i=0;i<10;++i) editorMoveVertical(1); return;
            case KB_RAWKEY_BS: editorBackspace(); return;
            case KB_RAWKEY_DELETE: editorDelete(); return;
            case KB_RAWKEY_ENTER: editorInsertNewline(); return;
            case KB_RAWKEY_TAB: editorInsertSpaces(4); return;
            default: return;
        }
    }
    if(code=='\r' || code=='\n') { editorInsertNewline(); return; }
    if(code=='\b' || code==127) { editorBackspace(); return; }
    if(code=='\t') { editorInsertSpaces(4); return; }
    if(code>=32 && code<=0x10FFFF) editorInsertCodepoint(code);
}

void ui_handle_key(int code, int raw)
{
    handleEditorKey(code,raw);
    editorEnsureCursorVisible();
}

static int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static void loadDisplayConfig(void)
{
    FILE *f = fopen("/dev_hdd0/tmp/ps3-arduino-studio-display.cfg", "r");
    if (f) { int sc=90, ox=0, oy=0; if (fscanf(f,"%d %d %d",&sc,&ox,&oy)==3) {
        viewScale=(float)clampInt(sc,70,100)/100.0f;
        viewOffsetX=clampInt(ox,-8,8); viewOffsetY=clampInt(oy,-8,8);
    } fclose(f); }
}
static void saveDisplayConfig(void)
{
    FILE *f=fopen("/dev_hdd0/tmp/ps3-arduino-studio-display.cfg","w");
    if(f) { fprintf(f,"%d %d %d",(int)(viewScale*100.0f),viewOffsetX,viewOffsetY); fclose(f); }
}
static int scaledCoord(int v, int center, float scale) { return center + (int)((v-center)*scale); }

static int logicalCoord(int v, int center, float scale, int offset)
{
    if (scale < 0.01f) scale = 1.0f;
    return (int)(((float)(v - center - offset)) / scale + center);
}

void ui_open_settings(void)
{
    if (!settingsOpen) { settingsOpen = 1; invalidateDisplay(); }
}

/* Hover is deliberately visual-only: it must never trigger a full RSX redraw. */
void ui_set_mouse(int x, int y, int visible, int buttons, int wheel)
{
    mouseX = x; mouseY = y; mouseVisible = visible;
    mouseButtons = buttons;
    if (wheel != 0 && !settingsOpen && !calibrationOpen && !editorDialogMode) {
        int totalLines = 1;
        for (int i=0; i<editorLength; ++i) if (editorBuffer[i]=='\\n') ++totalLines;
        int maxScroll = totalLines > 18 ? totalLines-18 : 0;
        int nextScroll = editorScrollLine - wheel*3;
        if (nextScroll < 0) nextScroll = 0;
        if (nextScroll > maxScroll) nextScroll = maxScroll;
        if (nextScroll != editorScrollLine) {
            editorScrollLine = nextScroll;
            invalidateEditor();
        }
    }
    const int w = (int)display_width, h = (int)display_height;
    const int s = h >= 1000 ? 2 : 1;
    int lx = logicalCoord(mouseX, w/2, viewScale, (viewOffsetX*w)/100);
    int ly = logicalCoord(mouseY, h/2, viewScale, (viewOffsetY*h)/100);
    if ((mouseButtons & 1) && !(previousMouseButtons & 1)) {
        const int workTop = 90*s;
        if (settingsOpen) {
            const int pw = 560*s, ph = 680*s;
            const int px = (w-pw)/2, py = (h-ph)/2;
            if (lx >= px+pw-112*s && lx <= px+pw-18*s &&
                ly >= py+ph-48*s && ly <= py+ph-12*s) {
                settingsOpen = 0;
                invalidateDisplay();
            }
        } else if (lx >= 5*s && lx <= 50*s &&
                   ly >= workTop+278*s && ly <= workTop+326*s) {
            settingsOpen = 1;
            invalidateDisplay();
        }
    }
    editorHandleMouse(lx,ly,mouseButtons);
    previousMouseButtons = mouseButtons;
}


static u32 rgb(u32 r, u32 g, u32 b) { return (r << 16) | (g << 8) | b; }
static u32 blend(u32 dst, u32 src, u32 a);

// Runtime icon assets are converted from PNG to a tiny RGBA format during CI.
// Header: "RGBA", width (big-endian u16), height (big-endian u16), then RGBA pixels.
struct UiIcon { const char *name; unsigned int width, height; unsigned char *pixels; };
static UiIcon uiIcons[12];
static int uiIconCount = 0;

static void loadIcon(const char *name)
{
    if (uiIconCount >= 12) return;
    const unsigned char *blob = 0;
    size_t blobSize = 0;
#define SELECT_ICON(n, sym) \
    if (strcmp(name, n) == 0) { blob = ps3_icon_##sym##_start; blobSize = (size_t)(ps3_icon_##sym##_end - ps3_icon_##sym##_start); }
    SELECT_ICON("files", files)
    else SELECT_ICON("boards", boards)
    else SELECT_ICON("libraries", libraries)
    else SELECT_ICON("search", search)
    else SELECT_ICON("debug", debug)
    else SELECT_ICON("serial", serial)
    else SELECT_ICON("settings", settings)
    else SELECT_ICON("verify", verify)
    else SELECT_ICON("upload", upload)
    else SELECT_ICON("folder", folder)
    else SELECT_ICON("new-file", new_file)
#undef SELECT_ICON
    if (!blob || blobSize < 8 || blob[0] != 'R' || blob[1] != 'G' ||
        blob[2] != 'B' || blob[3] != 'A') return;
    unsigned int iw = ((unsigned int)blob[4] << 8) | blob[5];
    unsigned int ih = ((unsigned int)blob[6] << 8) | blob[7];
    if (!iw || !ih || iw > 128 || ih > 128) return;
    size_t bytes = (size_t)iw * (size_t)ih * 4;
    if (blobSize != bytes + 8) return;
    unsigned char *pixels = (unsigned char *)malloc(bytes);
    if (!pixels) return;
    memcpy(pixels, blob + 8, bytes);
    uiIcons[uiIconCount].name = name;
    uiIcons[uiIconCount].width = iw;
    uiIcons[uiIconCount].height = ih;
    uiIcons[uiIconCount].pixels = pixels;
    ++uiIconCount;
}

static void releaseIcons(void)
{
    for (int i = 0; i < uiIconCount; ++i) {
        free(uiIcons[i].pixels);
        uiIcons[i].pixels = 0;
    }
    uiIconCount = 0;
}

static void drawIcon(u32 *fb, int pitch, int w, int h,
                     const char *name, int x, int y, int size)
{
    UiIcon *icon = 0;
    for (int i = 0; i < uiIconCount; ++i)
        if (strcmp(uiIcons[i].name, name) == 0) { icon = &uiIcons[i]; break; }
    if (!icon || !icon->pixels || size <= 0) return;
    x = scaledCoord(x, w/2, viewScale) + (viewOffsetX*w)/100;
    y = scaledCoord(y, h/2, viewScale) + (viewOffsetY*h)/100;
    int outSize = (int)(size * viewScale);
    if (outSize < 1) outSize = 1;
    int stride = pitch / 4;
    for (int dy = 0; dy < outSize; ++dy) {
        int py = y + dy;
        if (py < 0 || py >= h) continue;
        unsigned int sy = (unsigned int)((unsigned long long)dy * icon->height / outSize);
        for (int dx = 0; dx < outSize; ++dx) {
            int px = x + dx;
            if (px < 0 || px >= w) continue;
            unsigned int sx = (unsigned int)((unsigned long long)dx * icon->width / outSize);
            const unsigned char *p = icon->pixels + (sy * icon->width + sx) * 4;
            if (p[3]) fb[py * stride + px] = blend(fb[py * stride + px], rgb(p[0],p[1],p[2]), p[3]);
        }
    }
}

static u32 blend(u32 dst, u32 src, u32 a)
{
    u32 inv = 255 - a;
    u32 r = ((((src >> 16) & 255) * a) + (((dst >> 16) & 255) * inv)) / 255;
    u32 g = ((((src >> 8) & 255) * a) + (((dst >> 8) & 255) * inv)) / 255;
    u32 b = (((src & 255) * a) + ((dst & 255) * inv)) / 255;
    return rgb(r, g, b);
}

static void release_fonts(void)
{
    if (monoFace && monoFace != regularFace) FT_Done_Face(monoFace);
    monoFace = 0;
    if (semiFace) { FT_Done_Face(semiFace); semiFace = 0; }
    if (mediumFace) { FT_Done_Face(mediumFace); mediumFace = 0; }
    if (regularFace) { FT_Done_Face(regularFace); regularFace = 0; }
    if (ft) { FT_Done_FreeType(ft); ft = 0; }
    fontsReady = 0;
    fontInterLoaded = 0;
}

int ui_init(void)
{
    editorLength=(int)strlen(editorBuffer);
    editorCursor=0;
    editorScrollLine=0;
    release_fonts();
    loadDisplayConfig();
    if (FT_Init_FreeType(&ft) != 0) return 0;

    if (FT_New_Memory_Face(ft, ps3_inter_regular_start,
            (FT_Long)(ps3_inter_regular_end - ps3_inter_regular_start), 0, &regularFace) == 0) {
        fontInterLoaded = 1;
        FT_New_Memory_Face(ft, ps3_inter_medium_start,
            (FT_Long)(ps3_inter_medium_end - ps3_inter_medium_start), 0, &mediumFace);
        FT_New_Memory_Face(ft, ps3_inter_semibold_start,
            (FT_Long)(ps3_inter_semibold_end - ps3_inter_semibold_start), 0, &semiFace);
    }

    if (FT_New_Memory_Face(ft, ps3_go_mono_start,
            (FT_Long)(ps3_go_mono_end - ps3_go_mono_start), 0, &monoFace) != 0)
        monoFace = 0;

    if (!regularFace && monoFace) regularFace = monoFace;
    if (!monoFace && regularFace) monoFace = regularFace;
    if (!regularFace) {
        release_fonts();
        return 0;
    }
    fontsReady = 1;

    releaseIcons();
    loadIcon("files"); loadIcon("boards"); loadIcon("libraries");
    loadIcon("search"); loadIcon("debug"); loadIcon("serial");
    loadIcon("settings"); loadIcon("verify"); loadIcon("upload");
    loadIcon("folder"); loadIcon("new-file");
    return 1;
}

void ui_shutdown(void) { releaseIcons(); release_fonts(); }

static void fillRect(u32 *fb, int pitch, int w, int h,
                     int x, int y, int rw, int rh, u32 color)
{

    x=scaledCoord(x,w/2,viewScale)+(viewOffsetX*w)/100;
    y=scaledCoord(y,h/2,viewScale)+(viewOffsetY*h)/100;
    rw=(int)(rw*viewScale); rh=(int)(rh*viewScale);
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + rw > w ? w : x + rw, y1 = y + rh > h ? h : y + rh;
    if (x1 <= x0 || y1 <= y0) return;
    int stride = pitch / 4;
    for (int py = y0; py < y1; ++py) {
        u32 *row = fb + py * stride;
        for (int px = x0; px < x1; ++px) row[px] = color;
    }
}

static const unsigned char bitmapFont[36][7] = {
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
 {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
 {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
 {14,17,17,15,1,1,14}
};
static int bitmapIndex(unsigned char c)
{
    if(c>='a' && c<='z') c=(unsigned char)(c-'a'+'A');
    if(c>='A' && c<='Z') return c-'A';
    if(c>='0' && c<='9') return 26+c-'0';
    return -1;
}
static void drawBitmapText(u32 *fb,int pitch,int w,int h,const char *str,
                           int x,int baseline,int size,u32 color)
{
    int scale=size>=14?2:1, pen=x, stride=pitch/4;
    int top=baseline-7*scale;
    while(*str) {
        unsigned char c=(unsigned char)*str++;
        int idx=bitmapIndex(c);
        if(idx>=0) {
            for(int yy=0;yy<7;++yy) for(int xx=0;xx<5;++xx) {
                if(!(bitmapFont[idx][yy]&(1<<(4-xx)))) continue;
                int px=pen+xx*scale, py=top+yy*scale;
                for(int sy=0;sy<scale;++sy) for(int sx=0;sx<scale;++sx)
                    if(px+sx>=0 && px+sx<w && py+sy>=0 && py+sy<h)
                        fb[(py+sy)*stride+px+sx]=color;
            }
        } else if(c=='.' || c==':' || c=='|' || c=='-' || c=='_' || c=='/' || c=='+' || c=='(' || c==')') {
            int px=pen+2*scale, py=top+((c=='.')?6:3)*scale;
            if(c=='-') { for(int k=0;k<4*scale;++k) if(pen+k>=0&&pen+k<w&&py>=0&&py<h) fb[py*stride+pen+k]=color; }
            else if(c=='_') { for(int k=0;k<5*scale;++k) if(pen+k>=0&&pen+k<w&&top+7*scale-1<h) fb[(top+7*scale-1)*stride+pen+k]=color; }
            else if(px>=0&&px<w&&py>=0&&py<h) fb[py*stride+px]=color;
        }
        pen+=6*scale;
    }
}

static void drawText(u32 *fb, int pitch, int w, int h, FT_Face face,
                     const char *str, int x, int baseline, int size, u32 color)
{

    if (!str) return;
    x=scaledCoord(x,w/2,viewScale)+(viewOffsetX*w)/100;
    baseline=scaledCoord(baseline,h/2,viewScale)+(viewOffsetY*h)/100;
    size=(int)(size*viewScale); if(size<7) size=7;
    if (!fontsReady || !face) { drawBitmapText(fb,pitch,w,h,str,x,baseline,size,color); return; }
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)size);
    int penX = x, stride = pitch / 4;
    while (*str) {
        unsigned char ch=(unsigned char)*str++;
        if(ch<32)continue;
        unsigned int cp=ch;
        if(ch>=0xC2 && ch<=0xDF && ((unsigned char)str[0]&0xC0)==0x80) { cp=((ch&31)<<6)|((unsigned char)str[0]&63); ++str; }
        else if(ch>=0xE0 && ch<=0xEF && ((unsigned char)str[0]&0xC0)==0x80 && ((unsigned char)str[1]&0xC0)==0x80) { cp=((ch&15)<<12)|(((unsigned char)str[0]&63)<<6)|((unsigned char)str[1]&63); str+=2; }
        else if(ch>=0xF0 && ch<=0xF7 && ((unsigned char)str[0]&0xC0)==0x80 && ((unsigned char)str[1]&0xC0)==0x80 && ((unsigned char)str[2]&0xC0)==0x80) { cp=((ch&7)<<18)|(((unsigned char)str[0]&63)<<12)|(((unsigned char)str[1]&63)<<6)|((unsigned char)str[2]&63); str+=3; }
        if(FT_Load_Char(face,(FT_ULong)cp,FT_LOAD_DEFAULT)!=0)continue;
        if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) continue;
        FT_Bitmap *bm = &face->glyph->bitmap;
        int left = penX + face->glyph->bitmap_left;
        int top = baseline - face->glyph->bitmap_top;
        for (unsigned int by = 0; by < bm->rows; ++by) {
            int sy = top + (int)by;
            if (sy < 0 || sy >= h) continue;
            const unsigned char *srcRow = bm->pitch >= 0
                ? bm->buffer + by * bm->pitch
                : bm->buffer + (bm->rows - 1 - by) * (unsigned int)(-bm->pitch);
            for (unsigned int bx = 0; bx < bm->width; ++bx) {
                int sx = left + (int)bx;
                if (sx < 0 || sx >= w) continue;
                unsigned int alpha = bm->pixel_mode == FT_PIXEL_MODE_GRAY ? srcRow[bx] :
                    (bm->pixel_mode == FT_PIXEL_MODE_MONO
                     ? ((srcRow[bx >> 3] & (0x80 >> (bx & 7))) ? 255 : 0) : 0);
                if (alpha) {
                    u32 *p = &fb[sy * stride + sx];
                    *p = blend(*p, color, alpha);
                }
            }
        }
        penX += (int)(face->glyph->advance.x >> 6);
    }
}

static void label(u32 *fb, int pitch, int w, int h, FT_Face face,
                  const char *s, int x, int y, int size, u32 color)
{
    drawText(fb, pitch, w, h, face, s, x, y + size, size, color);
}


static void draw_editor_line(u32 *fb,int pitch,int w,int h,int visibleLine)
{
    const int scale=h>=1000?2:1;
    const int topH=42*scale, toolH=48*scale, statusH=25*scale, consoleH=150*scale;
    const int railW=54*scale, explorerW=218*scale;
    const int workTop=topH+toolH, consoleY=h-statusH-consoleH;
    const int editorX=railW+explorerW, editorW=w-editorX;
    const int codeTop=workTop+52*scale, lineH=24*scale;
    const int numberX=editorX+18*scale, codeX=editorX+68*scale, fs=editorFontSize*scale;
    int charW=(editorFontSize*9+7)/14; if(charW<6) charW=6;
    const u32 bg=rgb(12,15,22), fg=rgb(245,248,255);
    const u32 numberColor=rgb(130,145,166);
    FT_Face mono=monoFace?monoFace:regularFace;
    int yy=codeTop+visibleLine*lineH;
    if(yy+lineH>=consoleY) return;
    fillRect(fb,pitch,w,h,editorX,yy,editorW,lineH,bg);

    int targetLine=editorScrollLine+visibleLine;
    int pos=0,line=0;
    while(pos<editorLength && line<targetLine)
        if(editorBuffer[pos++]=='\n') ++line;
    int end=pos;
    while(end<editorLength && editorBuffer[end]!='\n') ++end;

    char num[8];
    sprintf(num,"%d",targetLine+1);
    label(fb,pitch,w,h,mono,num,numberX,yy,fs-1,numberColor);
    char lineText[192];
    int count=end-pos;
    if(count>180) count=180;
    if(count>0) memcpy(lineText,editorBuffer+pos,(size_t)count);
    lineText[count]=0;
    if(editorHasSelection()) {
        int selA=editorSelectionStart>pos?editorSelectionStart:pos;
        int selB=editorSelectionEnd<end?editorSelectionEnd:end;
        if(selB>selA) {
            int sx=codeX+utf8Count(editorBuffer,pos,selA)*charW*scale;
            int sw=utf8Count(editorBuffer,selA,selB)*charW*scale;
            fillRect(fb,pitch,w,h,sx,yy+scale,sw,lineH-2*scale,rgb(47,91,112));
        }
    }
    /* Recover block-comment state at this line without allocating memory. */
    int inBlockComment=0, scan=0;
    while(scan<pos) {
        char c=editorBuffer[scan];
        if(inBlockComment) {
            if(c=='*' && scan+1<pos && editorBuffer[scan+1]=='/') { inBlockComment=0; scan+=2; }
            else ++scan;
        } else if(c=='/' && scan+1<pos && editorBuffer[scan+1]=='/') {
            while(scan<pos && editorBuffer[scan]!='\n') ++scan;
        } else if(c=='/' && scan+1<pos && editorBuffer[scan+1]=='*') {
            inBlockComment=1; scan+=2;
        } else if(c=='"' || c=='\'') {
            char quote=c; ++scan;
            while(scan<pos) {
                if(editorBuffer[scan]=='\\' && scan+1<pos) { scan+=2; continue; }
                if(editorBuffer[scan++]==quote) break;
            }
        } else ++scan;
    }
    /* Tokenize only this dirty line. */
    int i=0;
    while(i<count) {
        int start=i, finish=i+1;
        u32 tokenColor=fg;
        char ch=lineText[i];
        if(inBlockComment) {
            tokenColor=rgb(155,180,205);
            while(finish<count) {
                if(lineText[finish-1]=='*' && lineText[finish]=='/') { ++finish; inBlockComment=0; break; }
                ++finish;
            }
        } else if(ch=='/' && i+1<count && lineText[i+1]=='/') {
            tokenColor=rgb(170,195,215); finish=count;
        } else if(ch=='/' && i+1<count && lineText[i+1]=='*') {
            tokenColor=rgb(112,132,145); finish=i+2; inBlockComment=1;
            while(finish<count) {
                if(lineText[finish-1]=='*' && lineText[finish]=='/') { ++finish; inBlockComment=0; break; }
                ++finish;
            }
        } else if(ch=='"' || ch=='\'') {
            char quote=ch; tokenColor=rgb(255,190,105); finish=i+1;
            while(finish<count) {
                if(lineText[finish]=='\\' && finish+1<count) { finish+=2; continue; }
                if(lineText[finish++]==quote) break;
            }
        } else if(ch>='0' && ch<='9') {
            tokenColor=rgb(207,155,255);
            while(finish<count && ((lineText[finish]>='0'&&lineText[finish]<='9') ||
                  lineText[finish]=='.' || lineText[finish]=='x' ||
                  (lineText[finish]>='a'&&lineText[finish]<='f') ||
                  (lineText[finish]>='A'&&lineText[finish]<='F'))) ++finish;
        } else if((ch>='A'&&ch<='Z') || (ch>='a'&&ch<='z') || ch=='_') {
            while(finish<count && ((lineText[finish]>='A'&&lineText[finish]<='Z') ||
                  (lineText[finish]>='a'&&lineText[finish]<='z') ||
                  (lineText[finish]>='0'&&lineText[finish]<='9') || lineText[finish]=='_')) ++finish;
            int n=finish-start;
            if((n==4 && !strncmp(lineText+start,"void",4)) ||
               (n==3 && !strncmp(lineText+start,"int",3)) ||
               (n==5 && !strncmp(lineText+start,"float",5)) ||
               (n==4 && !strncmp(lineText+start,"bool",4)) ||
               (n==2 && !strncmp(lineText+start,"if",2)) ||
               (n==4 && !strncmp(lineText+start,"else",4)) ||
               (n==3 && !strncmp(lineText+start,"for",3)) ||
               (n==5 && !strncmp(lineText+start,"while",5)) ||
               (n==6 && !strncmp(lineText+start,"return",6)) ||
               (n==5 && !strncmp(lineText+start,"const",5)))
                tokenColor=rgb(105,190,255);
            else if((n==7 && !strncmp(lineText+start,"pinMode",7)) ||
                    (n==12 && !strncmp(lineText+start,"digitalWrite",12)) ||
                    (n==5 && !strncmp(lineText+start,"delay",5)) ||
                    (n==5 && !strncmp(lineText+start,"setup",5)) ||
                    (n==4 && !strncmp(lineText+start,"loop",4)) ||
                    (n==6 && !strncmp(lineText+start,"Serial",6)))
                tokenColor=rgb(75,245,190);
        }
        char token[192];
        int n=finish-start; if(n>190) n=190;
        memcpy(token,lineText+start,(size_t)n); token[n]=0;
        label(fb,pitch,w,h,mono,token,codeX+utf8Count(lineText,0,start)*charW*scale,yy,fs,tokenColor);
        i=finish;
    }
    if(editorLineOf(editorCursor)==targetLine) {
        int column=utf8Count(editorBuffer,editorLineStart(editorCursor),editorCursor);
        int cx=codeX+column*charW*scale;
        fillRect(fb,pitch,w,h,cx,yy+2*scale,2*scale,lineH-4*scale,rgb(70,255,220));
    }
}

static void draw_editor_content(void)
{
    if(!color_buffer[curr_fb] || !display_width || !display_height) return;
    u32 *fb=color_buffer[curr_fb];
    int w=(int)display_width,h=(int)display_height,pitch=(int)color_pitch;
    for(int line=0;line<18;++line) draw_editor_line(fb,pitch,w,h,line);
}

static void draw_base_interface(void)
{
    if (!color_buffer[curr_fb] || !display_width || !display_height) return;
    u32 *fb = color_buffer[curr_fb];
    const int w = (int)display_width, h = (int)display_height, pitch = (int)color_pitch;
    const int s = h >= 1000 ? 2 : 1;
    /* Clear the complete framebuffer first; scaled content leaves safe margins. */
    for (int cy=0; cy<h; ++cy) {
        u32 *row=fb+cy*(pitch/4);
        for (int cx=0; cx<w; ++cx) row[cx]=rgb(3,5,8);
    }

    const u32 bg=rgb(14,17,23), panel=rgb(22,26,35), panel2=rgb(27,32,42);
    const u32 line=rgb(43,49,62), muted=rgb(132,143,160), fg=rgb(224,231,239);
    const u32 aqua=rgb(48,218,190), purple=rgb(158,119,255), green=rgb(128,218,139);
    const u32 orange=rgb(230,174,105), blue=rgb(112,169,255);
    FT_Face regular = regularFace, strong = semiFace ? semiFace : regularFace;
    FT_Face mono = monoFace ? monoFace : regularFace;

    const int topH=42*s, toolH=48*s, statusH=25*s, consoleH=150*s;
    const int railW=54*s, explorerW=218*s, workTop=topH+toolH;
    const int consoleY=h-statusH-consoleH, editorX=railW+explorerW;
    const int editorW=w-editorX;

    fillRect(fb,pitch,w,h,0,0,w,h,bg);

    /* Window title */
    fillRect(fb,pitch,w,h,0,0,w,topH,panel);
    fillRect(fb,pitch,w,h,0,topH-1,w,1,line);
    fillRect(fb,pitch,w,h,16*s,12*s,18*s,18*s,aqua);
    fillRect(fb,pitch,w,h,21*s,16*s,8*s,10*s,bg);
    label(fb,pitch,w,h,strong,"PS3 ARDUINO STUDIO",43*s,10*s,15*s,fg);
    label(fb,pitch,w,h,regular,"PROJECT  /  SKETCH_UNTITLED",270*s,12*s,12*s,muted);
    label(fb,pitch,w,h,regular,"-   []   X",w-94*s,12*s,12*s,muted);

    /* Toolbar */
    fillRect(fb,pitch,w,h,0,topH,w,toolH,rgb(18,22,29));
    fillRect(fb,pitch,w,h,0,workTop-1,w,1,line);
    fillRect(fb,pitch,w,h,16*s,topH+9*s,94*s,30*s,rgb(24,70,66));
    drawIcon(fb,pitch,w,h,"verify",20*s,topH+15*s,18*s);
    label(fb,pitch,w,h,strong,"VERIFY",43*s,topH+15*s,12*s,aqua);
    fillRect(fb,pitch,w,h,119*s,topH+9*s,94*s,30*s,rgb(31,54,48));
    drawIcon(fb,pitch,w,h,"upload",123*s,topH+15*s,18*s);
    label(fb,pitch,w,h,strong,"UPLOAD",147*s,topH+15*s,12*s,green);
    fillRect(fb,pitch,w,h,230*s,topH+9*s,1,30*s,line);
    fillRect(fb,pitch,w,h,250*s,topH+9*s,310*s,30*s,panel2);
    label(fb,pitch,w,h,regular,"BOARD  |  Arduino Uno",264*s,topH+15*s,12*s,fg);
    label(fb,pitch,w,h,regular,"BOARD NOT CONNECTED",w-210*s,topH+16*s,10*s,muted);

    /* Activity rail */
    fillRect(fb,pitch,w,h,0,workTop,railW,consoleY-workTop,rgb(17,21,28));
    fillRect(fb,pitch,w,h,railW-1,workTop,1,consoleY-workTop,line);
    fillRect(fb,pitch,w,h,0,workTop+14*s,3*s,34*s,aqua);
    drawIcon(fb,pitch,w,h,"files",17*s,workTop+14*s,20*s);
    drawIcon(fb,pitch,w,h,"boards",17*s,workTop+60*s,20*s);
    drawIcon(fb,pitch,w,h,"libraries",17*s,workTop+106*s,20*s);
    drawIcon(fb,pitch,w,h,"search",17*s,workTop+152*s,20*s);
    drawIcon(fb,pitch,w,h,"debug",17*s,workTop+198*s,20*s);
    drawIcon(fb,pitch,w,h,"serial",17*s,workTop+244*s,20*s);
    drawIcon(fb,pitch,w,h,"settings",17*s,workTop+290*s,20*s);

    /* Explorer */
    fillRect(fb,pitch,w,h,railW,workTop,explorerW,consoleY-workTop,panel);
    fillRect(fb,pitch,w,h,railW+explorerW-1,workTop,1,consoleY-workTop,line);
    label(fb,pitch,w,h,strong,"EXPLORER",railW+16*s,workTop+13*s,11*s,muted);
    label(fb,pitch,w,h,strong,"SKETCH_UNTITLED",railW+14*s,workTop+43*s,11*s,fg);
    label(fb,pitch,w,h,regular,"v  sketch",railW+23*s,workTop+73*s,12*s,aqua);
    label(fb,pitch,w,h,regular,"    sketch.ino",railW+34*s,workTop+100*s,12*s,fg);
    label(fb,pitch,w,h,regular,"    README.md",railW+34*s,workTop+128*s,12*s,muted);
    fillRect(fb,pitch,w,h,railW+10*s,workTop+151*s,explorerW-20*s,1,line);
    label(fb,pitch,w,h,strong,"BOARDS",railW+16*s,workTop+169*s,11*s,muted);
    label(fb,pitch,w,h,regular,"No board selected",railW+16*s,workTop+194*s,11*s,muted);
    label(fb,pitch,w,h,strong,"LIBRARIES",railW+16*s,workTop+235*s,11*s,muted);
    label(fb,pitch,w,h,regular,"Manage libraries...",railW+16*s,workTop+260*s,11*s,muted);

    /* Editor tabs */
    fillRect(fb,pitch,w,h,editorX,workTop,editorW,38*s,panel);
    fillRect(fb,pitch,w,h,editorX,workTop+37*s,editorW,1,line);
    fillRect(fb,pitch,w,h,editorX+1,workTop+1,150*s,36*s,bg);
    fillRect(fb,pitch,w,h,editorX+1,workTop+35*s,150*s,2*s,aqua);
    label(fb,pitch,w,h,regular,"sketch.ino   x",editorX+15*s,workTop+11*s,12*s,fg);
    label(fb,pitch,w,h,regular,"+",editorX+166*s,workTop+10*s,16*s,muted);
    label(fb,pitch,w,h,regular,"...",w-35*s,workTop+11*s,14*s,muted);

    draw_editor_content();

    /* Console */
    fillRect(fb,pitch,w,h,editorX,consoleY,w-editorX,consoleH,rgb(17,21,28));
    fillRect(fb,pitch,w,h,editorX,consoleY,w-editorX,1,line);
    label(fb,pitch,w,h,strong,"OUTPUT",editorX+18*s,consoleY+10*s,11*s,fg);
    label(fb,pitch,w,h,regular,"PROBLEMS",editorX+100*s,consoleY+10*s,11*s,muted);
    label(fb,pitch,w,h,regular,"DEBUG CONSOLE",editorX+198*s,consoleY+10*s,11*s,muted);
    label(fb,pitch,w,h,regular,"SERIAL MONITOR",editorX+330*s,consoleY+10*s,11*s,muted);
    fillRect(fb,pitch,w,h,editorX+15*s,consoleY+33*s,54*s,2*s,aqua);
    label(fb,pitch,w,h,mono,"PS3 Arduino Studio ready.",editorX+18*s,consoleY+48*s,11*s,green);
    label(fb,pitch,w,h,mono,"Keyboard editor active | saving and compile are next steps.",
          editorX+18*s,consoleY+70*s,10*s,muted);

    /* Status */
    fillRect(fb,pitch,w,h,0,h-statusH,w,statusH,rgb(24,78,72));
    label(fb,pitch,w,h,strong,"READY",12*s,h-statusH+4*s,10*s,rgb(230,255,250));
    label(fb,pitch,w,h,regular,"Arduino Uno  |  C++  |  UTF-8",
          100*s,h-statusH+4*s,10*s,rgb(214,231,228));
    label(fb,pitch,w,h,regular,
          keyboardConnected ? "USB KEYBOARD READY" : "USB KEYBOARD NOT FOUND",
          w-250*s,h-statusH+4*s,9*s,
          keyboardConnected ? aqua : orange);
    if(calibrationOpen && !settingsOpen) {
        const int pw=430*s, ph=190*s, px=(w-pw)/2, py=(h-ph)/2;
        fillRect(fb,pitch,w,h,px,py,pw,ph,rgb(29,35,46));
        fillRect(fb,pitch,w,h,px,py,pw,2*s,aqua);
        label(fb,pitch,w,h,strong,"DISPLAY CALIBRATION",px+22*s,py+17*s,16*s,fg);
        label(fb,pitch,w,h,regular,"L1 / R1: select setting   |   ARROWS: adjust",px+22*s,py+49*s,10*s,muted);
        label(fb,pitch,w,h,regular,calibrationItem==0?"> SCALE": "  SCALE",px+22*s,py+82*s,12*s,calibrationItem==0?aqua:fg);
        label(fb,pitch,w,h,regular,calibrationItem==1?"> HORIZONTAL": "  HORIZONTAL",px+22*s,py+108*s,12*s,calibrationItem==1?aqua:fg);
        label(fb,pitch,w,h,regular,calibrationItem==2?"> VERTICAL": "  VERTICAL",px+22*s,py+134*s,12*s,calibrationItem==2?aqua:fg);
        char value[48];
        if(calibrationItem==0) sprintf(value,"VALUE: %d%%",(int)(viewScale*100.0f));
        else if(calibrationItem==1) sprintf(value,"VALUE: %d",viewOffsetX);
        else sprintf(value,"VALUE: %d",viewOffsetY);
        label(fb,pitch,w,h,mono,value,px+260*s,py+102*s,12*s,green);
        label(fb,pitch,w,h,regular,"CIRCLE: reset   |   TRIANGLE: close and save",px+22*s,py+164*s,10*s,muted);
    }

    if(editorDialogMode && !settingsOpen && !calibrationOpen) {
        const int pw=560*s, ph=(editorDialogMode==2?230:180)*s, px=(w-pw)/2, py=(h-ph)/2;
        fillRect(fb,pitch,w,h,px,py,pw,ph,rgb(25,31,41));
        fillRect(fb,pitch,w,h,px,py,pw,3*s,aqua);
        label(fb,pitch,w,h,strong,editorDialogMode==1?"FIND TEXT":(editorDialogMode==2?"FIND AND REPLACE":"GO TO LINE"),px+22*s,py+16*s,16*s,fg);
        if(editorDialogMode==3) {
            fillRect(fb,pitch,w,h,px+22*s,py+66*s,516*s,38*s,panel2);
            label(fb,pitch,w,h,mono,editorLineText,px+34*s,py+75*s,13*s,aqua);
        } else {
            fillRect(fb,pitch,w,h,px+22*s,py+58*s,516*s,38*s,panel2);
            label(fb,pitch,w,h,regular,"Find",px+30*s,py+38*s,10*s,muted);
            label(fb,pitch,w,h,mono,editorFindText,px+34*s,py+66*s,13*s,editorDialogFocus==0?aqua:fg);
            if(editorDialogMode==2) {
                fillRect(fb,pitch,w,h,px+22*s,py+132*s,516*s,38*s,panel2);
                label(fb,pitch,w,h,regular,"Replace with  (TAB switches fields)",px+30*s,py+110*s,10*s,muted);
                label(fb,pitch,w,h,mono,editorReplaceText,px+34*s,py+140*s,13*s,editorDialogFocus==1?aqua:fg);
            }
        }
        label(fb,pitch,w,h,regular,"ENTER: confirm   |   ESC: cancel",px+22*s,py+ph-28*s,10*s,muted);
    }

    if(settingsOpen) {
        const int pw=560*s, ph=680*s, px=(w-pw)/2, py=(h-ph)/2;
        fillRect(fb,pitch,w,h,px,py,pw,ph,rgb(25,31,41));
        fillRect(fb,pitch,w,h,px,py,pw,3*s,aqua);
        label(fb,pitch,w,h,strong,"SETTINGS  /  KEYBOARD & CONTROLS",px+24*s,py+18*s,16*s,fg);
        label(fb,pitch,w,h,regular,"KEYBOARD USB",px+24*s,py+62*s,12*s,aqua);
        label(fb,pitch,w,h,mono,"F1                 Open settings",px+28*s,py+82*s,10*s,fg);
        label(fb,pitch,w,h,mono,"ESC                Exit application",px+28*s,py+104*s,10*s,fg);
        label(fb,pitch,w,h,mono,"TEXT               Insert characters",px+28*s,py+126*s,10*s,fg);
        label(fb,pitch,w,h,mono,"ARROWS             Move code cursor",px+28*s,py+148*s,10*s,fg);
        label(fb,pitch,w,h,mono,"ENTER              Insert new line",px+28*s,py+170*s,10*s,fg);
        label(fb,pitch,w,h,mono,"BACKSPACE / DEL    Delete character",px+28*s,py+192*s,10*s,fg);
        label(fb,pitch,w,h,mono,"TAB                Insert four spaces",px+28*s,py+214*s,10*s,fg);
        label(fb,pitch,w,h,mono,"HOME / END         Line start / end",px+28*s,py+236*s,10*s,fg);
        label(fb,pitch,w,h,mono,"PAGE UP / DOWN     Move by ten lines",px+28*s,py+258*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL+A             Select all code",px+28*s,py+280*s,10*s,fg);
        label(fb,pitch,w,h,mono,"BACKSPACE / DEL    Delete selected code",px+28*s,py+302*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL+Z             Undo last edit",px+28*s,py+324*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL+Y             Redo last edit",px+28*s,py+346*s,10*s,fg);
        label(fb,pitch,w,h,mono,"MOUSE CLICK + DRAG Select code",px+28*s,py+368*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL+F             Find next text",px+28*s,py+390*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL+H             Find and replace all",px+28*s,py+412*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL+G             Go to line",px+28*s,py+434*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CTRL +/-           Change editor font size",px+28*s,py+456*s,10*s,fg);
        label(fb,pitch,w,h,regular,"PS3 CONTROLLER",px+24*s,py+480*s,12*s,aqua);
        label(fb,pitch,w,h,mono,"START              Open / close settings",px+28*s,py+504*s,10*s,fg);
        label(fb,pitch,w,h,mono,"TRIANGLE           Open display calibration",px+28*s,py+526*s,10*s,fg);
        label(fb,pitch,w,h,mono,"ARROWS             Adjust selected calibration",px+28*s,py+548*s,10*s,fg);
        label(fb,pitch,w,h,mono,"L1 / R1            Select calibration item",px+28*s,py+570*s,10*s,fg);
        label(fb,pitch,w,h,mono,"CIRCLE             Reset calibration values",px+28*s,py+592*s,10*s,fg);
        label(fb,pitch,w,h,mono,"X                  Exit application",px+28*s,py+614*s,10*s,fg);
        fillRect(fb,pitch,w,h,px+pw-112*s,py+ph-48*s,94*s,34*s,rgb(24,70,66));
        label(fb,pitch,w,h,strong,"CLOSE",px+pw-88*s,py+ph-40*s,12*s,aqua);
    }

    char assetStatus[80];
    sprintf(assetStatus, "FONT: %s | ICONS %d/11",
            !fontsReady ? "BITMAP FALLBACK" : (fontInterLoaded ? "INTER" : "GO MONO"),
            uiIconCount);
    label(fb,pitch,w,h,mono,assetStatus,editorX+18*s,consoleY+91*s,10*s,
          uiIconCount == 11 ? green : orange);
    (void)blue;
}

/* Each RSX framebuffer keeps its own saved pixels beneath the cursor.
   Moving the mouse restores only the old cursor rectangle and paints the
   new one; the expensive FreeType/interface pass runs only when UI changes. */
int ui_handle_escape(void)
{
    if(editorDialogMode) { editorDialogClose(); return 1; }
    return 0;
}

static int cursorWasDrawn[2] = {0,0};
static int savedCursorX[2] = {0,0}, savedCursorY[2] = {0,0};
static u32 cursorUnderlay[2][9 * 17];

void ui_draw(void)
{
    if (curr_fb > 1 || !color_buffer[curr_fb]) return;
    const int index = (int)curr_fb;
    u32 *fb = color_buffer[index];
    const int w = (int)display_width, h = (int)display_height;
    const int stride = (int)color_pitch / 4;

    if (dirtyFramebuffers & (1u << index)) {
        draw_base_interface();
        dirtyFramebuffers &= ~(1u << index);
        editorDirtyFramebuffers &= ~(1u << index);
        editorFullDirty &= ~(1u << index);
        editorDirtyLines[index]=0;
        cursorWasDrawn[index] = 0;
    } else if (editorDirtyFramebuffers & (1u << index)) {
        if (cursorWasDrawn[index]) {
            for (int y=0; y<17; ++y) {
                int py=savedCursorY[index]+y;
                if (py<0 || py>=h) continue;
                for (int x=0; x<9; ++x) {
                    int px=savedCursorX[index]+x;
                    if (px>=0 && px<w)
                        fb[py*stride+px]=cursorUnderlay[index][y*9+x];
                }
            }
            cursorWasDrawn[index]=0;
        }
        if(editorFullDirty & (1u<<index)) {
            draw_editor_content();
            editorFullDirty &= ~(1u<<index);
            editorDirtyLines[index]=0;
        } else {
            unsigned int mask=editorDirtyLines[index];
            for(int line=0;line<18;++line)
                if(mask & (1u<<line)) draw_editor_line(fb,(int)color_pitch,w,h,line);
            editorDirtyLines[index]=0;
        }
        editorDirtyFramebuffers &= ~(1u<<index);
    }

    if (cursorWasDrawn[index]) {
        for (int y=0; y<17; ++y) {
            int py=savedCursorY[index]+y;
            if (py<0 || py>=h) continue;
            for (int x=0; x<9; ++x) {
                int px=savedCursorX[index]+x;
                if (px>=0 && px<w)
                    fb[py*stride+px]=cursorUnderlay[index][y*9+x];
            }
        }
        cursorWasDrawn[index]=0;
    }

    if (mouseVisible) {
        int cx=clampInt(mouseX,0,w-9), cy=clampInt(mouseY,0,h-17);
        for (int y=0; y<17; ++y)
            for (int x=0; x<9; ++x)
                cursorUnderlay[index][y*9+x]=fb[(cy+y)*stride+cx+x];

        for (int yy=0; yy<17; ++yy) {
            int span=(yy<10)?(yy/2+1):(17-yy);
            for (int xx=0; xx<span; ++xx) {
                u32 col=(xx==0 || yy==0 || xx==span-1 || yy==16)
                    ? rgb(5,8,12) : rgb(48,218,190);
                fb[(cy+yy)*stride+cx+xx]=col;
            }
        }
        savedCursorX[index]=cx;
        savedCursorY[index]=cy;
        cursorWasDrawn[index]=1;
    }
}

void ui_handle_input(int triangle,int left,int right,int up,int down,int l1,int r1,int circle,int start)
{
    static int wasTriangle=0,wasLeft=0,wasRight=0,wasUp=0,wasDown=0,wasL1=0,wasR1=0,wasCircle=0,wasStart=0;
    if(start&&!wasStart) { settingsOpen=!settingsOpen; invalidateDisplay(); }
    if(triangle&&!wasTriangle && !settingsOpen) { calibrationOpen=!calibrationOpen; invalidateDisplay(); if(!calibrationOpen) saveDisplayConfig(); }
    if(calibrationOpen) {
        if(l1&&!wasL1) { calibrationItem=(calibrationItem+2)%3; invalidateDisplay(); }
        if(r1&&!wasR1) { calibrationItem=(calibrationItem+1)%3; invalidateDisplay(); }
        int delta=(right&&!wasRight)||(up&&!wasUp)?1:((left&&!wasLeft)||(down&&!wasDown)?-1:0);
        if(delta) {
            if(calibrationItem==0) viewScale=(float)clampInt((int)(viewScale*100.0f)+delta,70,100)/100.0f;
            else if(calibrationItem==1) viewOffsetX=clampInt(viewOffsetX+delta,-8,8);
            else viewOffsetY=clampInt(viewOffsetY+delta,-8,8);
            invalidateDisplay();
        }
        if(circle&&!wasCircle) { viewScale=0.90f; viewOffsetX=0; viewOffsetY=0; invalidateDisplay(); }
    }
    wasTriangle=triangle; wasLeft=left; wasRight=right; wasUp=up; wasDown=down;
    wasL1=l1; wasR1=r1; wasCircle=circle; wasStart=start;
}
