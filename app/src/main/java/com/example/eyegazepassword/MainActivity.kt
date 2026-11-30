package com.example.eyegazepassword

import android.Manifest
import android.content.pm.PackageManager
import android.os.Bundle
import android.widget.Button
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import org.opencv.android.CameraBridgeViewBase
import org.opencv.android.JavaCamera2View
import org.opencv.android.OpenCVLoader
import org.opencv.core.Mat
import java.io.File

class MainActivity : AppCompatActivity(), CameraBridgeViewBase.CvCameraViewListener2 {

    private lateinit var cameraView: JavaCamera2View
    private lateinit var statusText: TextView
    private lateinit var modeButton: Button

    @Volatile
    private var passwordMode = false
    private var cameraStarted = false
    private var lastStatus = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        cameraView = findViewById(R.id.cameraView)
        statusText = findViewById(R.id.statusText)
        modeButton = findViewById(R.id.modeButton)

        modeButton.setOnClickListener {
            passwordMode = !passwordMode
            GazeJNI.resetInput()
            updateModeLabel()
        }
        findViewById<Button>(R.id.centerButton).setOnClickListener {
            GazeJNI.beginCenter()
        }
        findViewById<Button>(R.id.resetButton).setOnClickListener {
            GazeJNI.resetInput()
        }

        if (!OpenCVLoader.initDebug()) {
            statusText.text = "OpenCV 初始化失败"
        }

        updateModeLabel()

        if (ContextCompat.checkSelfPermission(this, Manifest.permission.CAMERA)
            == PackageManager.PERMISSION_GRANTED
        ) {
            setupCamera()
        } else {
            ActivityCompat.requestPermissions(
                this,
                arrayOf(Manifest.permission.CAMERA),
                100
            )
        }
    }

    private fun updateModeLabel() {
        modeButton.text = if (passwordMode) "切换视线演示" else "切换密码模式"
    }

    private fun setupCamera() {
        if (cameraStarted) return

        val cascades = copyCascades()
        val passwordPath = File(filesDir, "password.cfg").absolutePath
        if (!GazeJNI.initNative(cascades.absolutePath, passwordPath)) {
            statusText.text = "haarcascades 加载失败"
            return
        }

        cameraView.setCameraPermissionGranted()
        cameraView.setCameraIndex(CameraBridgeViewBase.CAMERA_ID_FRONT)
        cameraView.setMaxFrameSize(640, 480)
        cameraView.setCvCameraViewListener(this)
        cameraView.enableView()
        cameraStarted = true
    }

    private fun copyCascades(): File {
        val dir = File(filesDir, "haarcascades")
        if (!dir.exists()) {
            dir.mkdirs()
            assets.list("haarcascades")?.forEach { name ->
                assets.open("haarcascades/$name").use { input ->
                    File(dir, name).outputStream().use { output ->
                        input.copyTo(output)
                    }
                }
            }
        }
        return dir
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 100 &&
            grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED
        ) {
            setupCamera()
        } else if (requestCode == 100) {
            statusText.text = "没有相机权限"
        }
    }

    override fun onResume() {
        super.onResume()
        if (cameraStarted) {
            cameraView.enableView()
        }
    }

    override fun onPause() {
        super.onPause()
        if (cameraStarted) {
            cameraView.disableView()
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        if (cameraStarted) {
            cameraView.disableView()
        }
    }

    override fun onCameraViewStarted(width: Int, height: Int) {}

    override fun onCameraViewStopped() {}

    override fun onCameraFrame(inputFrame: CameraBridgeViewBase.CvCameraViewFrame): Mat {
        val rgba = inputFrame.rgba()
        val status = GazeJNI.processFrame(rgba.nativeObj, passwordMode)
        if (status != lastStatus) {
            lastStatus = status
            runOnUiThread {
                statusText.text = status
            }
        }
        return rgba
    }
}
