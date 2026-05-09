LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE    := moneyformat

LOCAL_SRC_FILES := main.cpp

LOCAL_CPPFLAGS := \
    -std=c++17 \
    -O2 \
    -fPIC \
    -fvisibility=hidden \
    -ffunction-sections \
    -fdata-sections \
    -mthumb

LOCAL_LDLIBS := \
    -llog \
    -ldl

LOCAL_LDFLAGS := \
    -Wl,--gc-sections

include $(BUILD_SHARED_LIBRARY)
