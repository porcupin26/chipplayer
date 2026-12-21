// Asks ChipPlayerActivity.httpGet, which uses HttpURLConnection.
#include "net/http.h"
#include <cstdlib>
#include <jni.h>

extern "C" void* SDL_GetAndroidJNIEnv(void);
extern "C" void* SDL_GetAndroidActivity(void);

namespace net {
Response get(const std::string& url, const Headers& headers, size_t limit, const std::atomic<bool>&) {
    Response r;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(64) != 0) { r.error = "No connection to the system"; return r; }
    const auto text = [&](jobject o) {
        std::string s;
        if (!o) return s;
        const char* c = env->GetStringUTFChars(static_cast<jstring>(o), nullptr);
        if (c) { s = c; env->ReleaseStringUTFChars(static_cast<jstring>(o), c); }
        return s;
    };
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    jclass type = activity ? env->GetObjectClass(activity) : nullptr;
    jmethodID method = type ? env->GetStaticMethodID(type, "httpGet", "(Ljava/lang/String;[Ljava/lang/String;I)[Ljava/lang/Object;") : nullptr;
    if (method) {
        jobjectArray fields = env->NewObjectArray(jsize(headers.size() * 2 + 2), env->FindClass("java/lang/String"), nullptr);
        jsize i = 0;
        for (const auto& [name, value] : headers) { env->SetObjectArrayElement(fields, i++, env->NewStringUTF(name.c_str())); env->SetObjectArrayElement(fields, i++, env->NewStringUTF(value.c_str())); }
        env->SetObjectArrayElement(fields, i++, env->NewStringUTF("User-Agent"));
        env->SetObjectArrayElement(fields, i++, env->NewStringUTF("ChipPlayer/" CHIPPLAYER_VERSION));
        // Status, redirect, error, body
        auto answer = static_cast<jobjectArray>(env->CallStaticObjectMethod(type, method, env->NewStringUTF(url.c_str()), fields, jint(limit)));
        if (!env->ExceptionCheck() && answer) {
            r.status = std::atoi(text(env->GetObjectArrayElement(answer, 0)).c_str());
            r.redirect = text(env->GetObjectArrayElement(answer, 1));
            r.error = text(env->GetObjectArrayElement(answer, 2));
            if (auto body = static_cast<jbyteArray>(env->GetObjectArrayElement(answer, 3))) {
                r.body.resize(size_t(env->GetArrayLength(body)));
                env->GetByteArrayRegion(body, 0, jsize(r.body.size()), reinterpret_cast<jbyte*>(r.body.data()));
            }
        }
    }
    if (env->ExceptionCheck()) { env->ExceptionClear(); r.status = 0; }
    if (!r.status && r.error.empty()) r.error = "The request failed";
    env->PopLocalFrame(nullptr);
    return r;
}
}
