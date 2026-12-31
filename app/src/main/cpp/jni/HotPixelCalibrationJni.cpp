#include <jni.h>
#include "develop/HotPixelCalibration.h"

namespace {
namespace cal = rawrcam::develop::calibration;
std::string stringFrom(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* chars = env->GetStringUTFChars(s, nullptr);
    if (!chars) return {};
    try {
        std::string result(chars);
        env->ReleaseStringUTFChars(s, chars);
        return result;
    } catch (...) { env->ReleaseStringUTFChars(s, chars); throw; }
}
}
#define CAL_JNI(name) Java_com_rawr_camera_integration_HotPixelCalibrationNative_##name
extern "C" JNIEXPORT jboolean JNICALL CAL_JNI(armNative)(JNIEnv* e, jobject, jstring dir, jstring device, jstring nonce, jstring lens) {
    try { return cal::arm(stringFrom(e, dir), stringFrom(e, device), stringFrom(e, nonce), stringFrom(e, lens)); }
    catch (...) { return JNI_FALSE; }
}
extern "C" JNIEXPORT void JNICALL CAL_JNI(rejectNative)(JNIEnv* e, jobject, jstring nonce, jstring reason) {
    try { cal::reject(stringFrom(e, nonce), stringFrom(e, reason)); } catch (...) {}
}
extern "C" JNIEXPORT void JNICALL CAL_JNI(cancelNative)(JNIEnv*, jobject) { cal::cancel(); }
extern "C" JNIEXPORT jstring JNICALL CAL_JNI(statusNative)(JNIEnv* e, jobject, jstring dir, jstring device) {
    try { return e->NewStringUTF(cal::status(stringFrom(e, dir), stringFrom(e, device)).c_str()); }
    catch (...) { return nullptr; }
}
extern "C" JNIEXPORT jbyteArray JNICALL CAL_JNI(exportNative)(JNIEnv* e, jobject, jstring dir, jstring device) {
    try {
        const auto bytes = cal::exportBundle(stringFrom(e, dir), stringFrom(e, device));
        if (bytes.empty() || bytes.size() > cal::kMaxBundleBytes) return nullptr;
        auto arr = e->NewByteArray(jsize(bytes.size()));
        if (arr) e->SetByteArrayRegion(arr, 0, jsize(bytes.size()), reinterpret_cast<const jbyte*>(bytes.data()));
        return arr;
    } catch (...) { return nullptr; }
}
extern "C" JNIEXPORT jboolean JNICALL CAL_JNI(importNative)(JNIEnv* e, jobject, jstring dir, jstring device, jbyteArray arr) {
    try {
        if (!arr) return JNI_FALSE;
        const auto n = e->GetArrayLength(arr);
        if (n <= 0 || std::size_t(n) > cal::kMaxBundleBytes) return JNI_FALSE;
        std::vector<uint8_t> bytes(static_cast<std::size_t>(n));
        e->GetByteArrayRegion(arr, 0, n, reinterpret_cast<jbyte*>(bytes.data()));
        if (e->ExceptionCheck()) return JNI_FALSE;
        return cal::importBundle(stringFrom(e, dir), stringFrom(e, device), bytes);
    } catch (...) { return JNI_FALSE; }
}
extern "C" JNIEXPORT jboolean JNICALL CAL_JNI(clearNative)(JNIEnv* e, jobject, jstring dir, jstring device) {
    try { return cal::clearBundle(stringFrom(e, dir), stringFrom(e, device)); }
    catch (...) { return JNI_FALSE; }
}

extern "C" JNIEXPORT jstring JNICALL CAL_JNI(progressNative)(JNIEnv* e, jobject, jstring nonce) {
    try { return e->NewStringUTF(cal::progress(stringFrom(e, nonce)).c_str()); }
    catch (...) { return nullptr; }
}
extern "C" JNIEXPORT jobjectArray JNICALL CAL_JNI(summariesNative)(JNIEnv* e, jobject, jstring dir, jstring device) {
    try {
        const auto maps = cal::summaries(stringFrom(e, dir), stringFrom(e, device));
        const auto stringClass = e->FindClass("java/lang/String");
        if (!stringClass) return nullptr;
        auto result = e->NewObjectArray(jsize(maps.size()*5), stringClass, nullptr);
        e->DeleteLocalRef(stringClass);
        if (!result) return nullptr;
        jsize i=0;
        for (const auto& m:maps) {
            for (const auto& value : {m.lens, m.label, std::to_string(m.width),
                                     std::to_string(m.height), std::to_string(m.sites)}) {
                auto str=e->NewStringUTF(value.c_str());
                if (!str) return nullptr;
                e->SetObjectArrayElement(result,i++,str);
                e->DeleteLocalRef(str);
                if (e->ExceptionCheck()) return nullptr;
            }
        }
        return result;
    } catch (...) { return nullptr; }
}
extern "C" JNIEXPORT jboolean JNICALL CAL_JNI(clearLensNative)(JNIEnv* e, jobject, jstring dir, jstring device, jstring lens) {
    try { return cal::clearLens(stringFrom(e, dir), stringFrom(e, device), stringFrom(e, lens)); }
    catch (...) { return JNI_FALSE; }
}
