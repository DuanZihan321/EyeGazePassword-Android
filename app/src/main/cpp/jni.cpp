#include <jni.h>

#include <string>

#include "mobile_core.h"

namespace {

MobileCore& core()
{
    static MobileCore instance;
    return instance;
}

std::string toStdString(JNIEnv* env, jstring value)
{
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) return {};
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

} // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_com_example_eyegazepassword_GazeJNI_initNative(JNIEnv* env, jobject,
                                                     jstring cascadeDir,
                                                     jstring passwordPath)
{
    std::string cascades = toStdString(env, cascadeDir);
    std::string password = toStdString(env, passwordPath);
    if (cascades.empty() || password.empty()) {
        return JNI_FALSE;
    }
    return core().init(cascades, password) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_example_eyegazepassword_GazeJNI_processFrame(JNIEnv* env, jobject,
                                                       jlong matAddr,
                                                       jboolean passwordMode)
{
    cv::Mat* mat = reinterpret_cast<cv::Mat*>(matAddr);
    if (!mat) {
        return env->NewStringUTF("NO FRAME");
    }
    std::string status = core().process(*mat, passwordMode == JNI_TRUE);
    return env->NewStringUTF(status.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_eyegazepassword_GazeJNI_beginCenter(JNIEnv*, jobject)
{
    core().beginCenter();
}

extern "C" JNIEXPORT void JNICALL
Java_com_example_eyegazepassword_GazeJNI_resetInput(JNIEnv*, jobject)
{
    core().resetInput();
}
