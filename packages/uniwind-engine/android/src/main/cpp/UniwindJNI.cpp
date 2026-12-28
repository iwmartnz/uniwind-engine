#include <jni.h>
#include "bridge/HybridUniwindEngine.hpp"

extern "C" {

JNIEXPORT jint JNICALL
Java_com_uniwind_engine_NativeInsetsObserver_nativeOnMetricsBatch(
    JNIEnv* /*env*/,
    jclass /*clazz*/,
    jdouble width,
    jdouble height,
    jdouble top,
    jdouble right,
    jdouble bottom,
    jdouble left,
    jdouble imeBottom,
    jdouble fontScale
) {
    return static_cast<jint>(
        uniwind::engine::HybridUniwindEngine::shared().onNativeMetricsBatch(
            width, height, top, right, bottom, left, imeBottom, fontScale
        )
    );
}

JNIEXPORT void JNICALL
Java_com_uniwind_engine_NativeInsetsObserver_nativeRecordTapOrigin(
    JNIEnv* /*env*/,
    jclass /*clazz*/,
    jdouble x,
    jdouble y
) {
    uniwind::engine::HybridUniwindEngine::shared().recordTapOrigin(x, y);
}

} // extern "C"
