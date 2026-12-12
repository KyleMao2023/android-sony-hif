LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := sony_editor_codec
LOCAL_SRC_FILES := prebuilt/$(TARGET_ARCH_ABI)/libsony_editor_codec.a
include $(PREBUILT_STATIC_LIBRARY)

include $(CLEAR_VARS)
LOCAL_MODULE := sony_editor
LOCAL_SRC_FILES := \
    editor_jni.cpp \
    image_store.cpp \
    gl_shaders.cpp \
    gl_engine.cpp

LOCAL_CPPFLAGS := -std=c++17 -O2 -fvisibility=hidden -Wall -Wextra -Werror
LOCAL_STATIC_LIBRARIES := sony_editor_codec
LOCAL_LDLIBS := -lEGL -lGLESv3 -landroid -ljnigraphics -llog -lm
LOCAL_LDFLAGS := -Wl,-z,max-page-size=16384 -Wl,--exclude-libs,ALL

include $(BUILD_SHARED_LIBRARY)
