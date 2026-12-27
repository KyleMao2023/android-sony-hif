#include "target_process.h"
#include <cstdio>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %s at %d\n",#x,__LINE__);return 1;}}while(0)
int main(){
    // Built-in default allowlist
    CHECK(isTargetProcess("com.miui.gallery"));
    CHECK(isTargetProcess("com.tencent.mm"));
    CHECK(isTargetProcess("jp.co.sony.ips.portalapp"));
    CHECK(isTargetProcess("com.tencent.mobileqq"));
    CHECK(isTargetProcess("com.xingin.xhs"));
    CHECK(isTargetProcess("com.android.fileexplorer"));
    CHECK(!isTargetProcess(nullptr));
    CHECK(!isTargetProcess(""));
    CHECK(!isTargetProcess("jp.co.sony.ips.portalapp:remote"));
    CHECK(!isTargetProcess("com.tencent.mm:tools"));
    CHECK(!isTargetProcess("com.tencent.mobileqq:MSF"));
    CHECK(!isTargetProcess("com.miui.gallery.extra"));
    CHECK(!isTargetProcess("com.android.systemui"));

    // External config parsing: BOM, CRLF, comments, exact & wildcard rules
    const char* cfg=
        "\xEF\xBB\xBF# header comment\r\n"
        "  com.miui.gallery  # inline comment\r\n"
        "com.tencent.mobileqq*\n"
        "com.xingin.xhs:*\n"
        "com.example.suite.*\n"
        "*\n"
        ":*\n"
        ".*\n"
        "# com.disabled.app\n";
    CHECK(matchTargetsConfig("com.miui.gallery",cfg));
    CHECK(!matchTargetsConfig("com.miui.gallery:remote",cfg));
    CHECK(matchTargetsConfig("com.tencent.mobileqq",cfg));
    CHECK(matchTargetsConfig("com.tencent.mobileqq:peak",cfg));
    CHECK(matchTargetsConfig("com.tencent.mobileqq:MSF",cfg));
    CHECK(!matchTargetsConfig("com.tencent.mobileqq.extra",cfg));
    CHECK(!matchTargetsConfig("com.tencent.mobileqq_other",cfg));
    CHECK(!matchTargetsConfig("com.xingin.xhs",cfg));
    CHECK(matchTargetsConfig("com.xingin.xhs:picker",cfg));
    CHECK(!matchTargetsConfig("com.xingin.xhs:",cfg));
    CHECK(matchTargetsConfig("com.example.suite.photo",cfg));
    CHECK(!matchTargetsConfig("com.example.suite.",cfg));
    CHECK(!matchTargetsConfig("com.disabled.app",cfg));
    CHECK(!matchTargetsConfig("com.android.systemui",cfg));
    CHECK(!matchTargetsConfig(nullptr,cfg));
    CHECK(!matchTargetsConfig("",cfg));

    // Empty/comment-only config disables all targets
    CHECK(!matchTargetsConfig("com.miui.gallery","# all disabled\n   \n"));

    std::puts("target process and external config tests passed");
}
