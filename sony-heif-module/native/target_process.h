#pragma once
#include <cstddef>
#include <cstring>
#include <string_view>

inline constexpr const char* kTargetsConfigPath = "/data/adb/sony_heif_entry/targets.txt";
inline constexpr size_t kMaxTargetsConfigBytes = 64u * 1024u;

inline bool isDefaultTargetProcess(const char* name){
    return name&&(!std::strcmp(name,"com.miui.gallery")||
                 !std::strcmp(name,"com.tencent.mm")||
                 !std::strcmp(name,"jp.co.sony.ips.portalapp")||
                 !std::strcmp(name,"com.tencent.mobileqq")||
                 !std::strcmp(name,"com.xingin.xhs")||
                 !std::strcmp(name,"com.android.fileexplorer"));
}

inline bool isTargetProcess(const char* name){
    return isDefaultTargetProcess(name);
}

inline bool matchTargetPattern(std::string_view processName,std::string_view pattern){
    if(processName.empty()||pattern.empty()||pattern=="*")return false;
    if(pattern.back()!='*')return processName==pattern;
    const std::string_view base=pattern.substr(0,pattern.size()-1);
    if(base.empty()||base==":"||base==".")return false;
    if(base.back()==':'||base.back()=='.'){
        return processName.size()>base.size()&&
               processName.compare(0,base.size(),base)==0;
    }
    return processName==base||
           (processName.size()>base.size()&&
            processName.compare(0,base.size(),base)==0&&
            processName[base.size()]==':');
}

inline bool matchTargetsConfig(const char* name,std::string_view configContent){
    if(!name||!*name)return false;
    const std::string_view proc(name);
    if(configContent.size()>=3&&
       static_cast<unsigned char>(configContent[0])==0xEFu&&
       static_cast<unsigned char>(configContent[1])==0xBBu&&
       static_cast<unsigned char>(configContent[2])==0xBFu){
        configContent.remove_prefix(3);
    }
    size_t pos=0;
    while(pos<configContent.size()){
        size_t end=configContent.find('\n',pos);
        if(end==std::string_view::npos)end=configContent.size();
        std::string_view line=configContent.substr(pos,end-pos);
        pos=(end<configContent.size())?(end+1):end;
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        const size_t hash=line.find('#');
        if(hash!=std::string_view::npos)line=line.substr(0,hash);
        while(!line.empty()&&(line.front()==' '||line.front()=='\t'))line.remove_prefix(1);
        while(!line.empty()&&(line.back()==' '||line.back()=='\t'))line.remove_suffix(1);
        if(!line.empty()&&matchTargetPattern(proc,line))return true;
    }
    return false;
}
