package com.example.eyegazepassword

object GazeJNI {
    init {
        System.loadLibrary("gaze")
    }

    external fun initNative(cascadeDir: String, passwordPath: String): Boolean
    external fun processFrame(matAddr: Long, passwordMode: Boolean): String
    external fun beginCenter()
    external fun resetInput()
}
