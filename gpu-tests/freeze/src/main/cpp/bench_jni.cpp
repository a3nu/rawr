#include <android/log.h>
#include <jni.h>

#include <atomic>
#include <fstream>
#include <string>

#include "FreezeBench.h"

namespace {
std::atomic<bool> cancelled{false};
std::atomic<bool> running{false};
}  // namespace

extern "C" JNIEXPORT void JNICALL Java_com_rawr_freezebench_Bench_cancel(JNIEnv*, jclass) { cancelled = true; }

extern "C" JNIEXPORT jstring JNICALL Java_com_rawr_freezebench_Bench_run(JNIEnv* env, jclass, jboolean full,
                                                                         jint samples, jstring logPath,
                                                                         jobject listener) {
    if (running.exchange(true)) return env->NewStringUTF("RESULT: a run is already active");
    cancelled = false;
    jclass type = env->GetObjectClass(listener);
    const jmethodID say = env->GetMethodID(type, "say", "(Ljava/lang/String;)V");
    const jmethodID thermal = env->GetMethodID(type, "thermal", "()I");
    const char* path = env->GetStringUTFChars(logPath, nullptr);
    std::ofstream log(path);
    env->ReleaseStringUTFChars(logPath, path);

    rawrcam::bench::Options options;
    options.full = full;
    options.samples = samples;
    options.cancel = &cancelled;
    // Flushed per record, so a crash or a killed process still leaves evidence.
    options.record = [&](const std::string& line) {
        log << line << std::endl;
        __android_log_write(ANDROID_LOG_INFO, "RawrFreeze", line.c_str());
    };
    options.say = [&](const std::string& line) {
        __android_log_write(ANDROID_LOG_INFO, "RawrFreeze", line.c_str());
        jstring text = env->NewStringUTF(line.c_str());
        env->CallVoidMethod(listener, say, text);
        env->DeleteLocalRef(text);
        if (env->ExceptionCheck()) env->ExceptionClear();
    };
    options.thermal = [&] { return int(env->CallIntMethod(listener, thermal)); };
    std::string summary;
    rawrcam::bench::run(options, summary);
    running = false;
    return env->NewStringUTF(summary.c_str());
}
