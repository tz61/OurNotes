package org.ournotes;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.ImageFormat;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.media.Image;
import android.media.ImageReader;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Size;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * The camera, for the QR code with which another device signs this one in. The code is read by the
 * app itself (core/qr_code.h, through code_scanner.cpp); its link goes to the app as one that another
 * app opens does.
 */
public class ScanActivity extends Activity implements SurfaceHolder.Callback {
    private static final int ASK = 1;

    /** The sign-in link in a code in the picture (its brightness, a byte a pixel), or null. */
    private static native String read(ByteBuffer pixels, int width, int height, int stride);

    private FrameLayout ground;
    private SurfaceView view;
    private TextView words;
    private Run run;  // while the camera is used
    private Size size;
    private int turn;  // degrees the sensor is turned by, against the device upright
    private boolean shown, front;
    private volatile boolean over;

    public static boolean hasCamera(Context context) {
        return context.getPackageManager().hasSystemFeature(PackageManager.FEATURE_CAMERA_ANY);
    }

    public static void open(Context context) {
        Intent intent = new Intent(context, ScanActivity.class);
        if (!(context instanceof Activity))
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        context.startActivity(intent);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        ground = new FrameLayout(this);
        ground.setBackgroundColor(Color.BLACK);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        ground.addView(view, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        words = new TextView(this);
        words.setText("Point the camera at the code that OurNotes shows on the other device");
        words.setTextColor(Color.WHITE);
        words.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        words.setGravity(Gravity.CENTER);
        words.setShadowLayer(6, 0, 1, Color.BLACK);
        final int pad = Math.round(24 * getResources().getDisplayMetrics().density);
        words.setPadding(pad, pad, pad, pad);
        ground.addView(words, new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM));
        Button close = new Button(this, null, android.R.attr.borderlessButtonStyle);
        close.setText("Cancel");
        close.setTextColor(Color.WHITE);
        close.setAllCaps(false);
        close.setOnClickListener(v -> finish());
        ground.addView(close, new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.START));
        // (from Android 15 on a window goes under the system's bars)
        ground.setOnApplyWindowInsetsListener((v, insets) -> {
            WindowInsets i = insets;
            words.setPadding(pad, pad, pad, pad + i.getSystemWindowInsetBottom());
            FrameLayout.LayoutParams at = (FrameLayout.LayoutParams) close.getLayoutParams();
            at.topMargin = i.getSystemWindowInsetTop();
            at.leftMargin = i.getSystemWindowInsetLeft();
            close.setLayoutParams(at);
            return insets;
        });
        setContentView(ground);
        ground.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            if (r - l != or - ol || b - t != ob - ot)
                ground.post(this::fit);
        });
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] {Manifest.permission.CAMERA}, ASK);
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        if (code != ASK)
            return;
        if (results.length > 0 && results[0] == PackageManager.PERMISSION_GRANTED)
            start();
        else
            words.setText("OurNotes may not use the camera. Allow it in the system's settings, or paste the link instead.");
    }

    @Override
    protected void onResume() {
        super.onResume();
        front = true;
        start();
    }

    @Override
    protected void onPause() {
        front = false;
        stop();
        super.onPause();
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {}

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        shown = true;
        start();
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        shown = false;
        stop();
    }

    // The picture as large as covers the window, in its own proportions
    private void fit() {
        if (size == null || ground.getWidth() == 0)
            return;
        int screen = 0;
        switch (getWindowManager().getDefaultDisplay().getRotation()) {
            case Surface.ROTATION_90: screen = 90; break;
            case Surface.ROTATION_180: screen = 180; break;
            case Surface.ROTATION_270: screen = 270; break;
            default: break;
        }
        boolean across = (turn - screen + 360) % 180 != 0;
        float w = across ? size.getHeight() : size.getWidth(), h = across ? size.getWidth() : size.getHeight();
        float by = Math.max(ground.getWidth() / w, ground.getHeight() / h);
        int width = Math.round(w * by), height = Math.round(h * by);
        FrameLayout.LayoutParams p = (FrameLayout.LayoutParams) view.getLayoutParams();
        if (p.width != width || p.height != height)
            view.setLayoutParams(new FrameLayout.LayoutParams(width, height, Gravity.CENTER));
    }

    private void fail(String why) {
        runOnUiThread(() -> {
            if (!over)
                words.setText(why);
        });
    }

    private void start() {
        if (!front || !shown || over || run != null
                || checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED)
            return;
        CameraManager manager = (CameraManager) getSystemService(Context.CAMERA_SERVICE);
        try {
            String id = null;
            for (String each : manager.getCameraIdList()) {
                Integer facing = manager.getCameraCharacteristics(each).get(CameraCharacteristics.LENS_FACING);
                if (id == null || (facing != null && facing == CameraCharacteristics.LENS_FACING_BACK)) {
                    id = each;
                    if (facing != null && facing == CameraCharacteristics.LENS_FACING_BACK)
                        break;
                }
            }
            if (id == null) {
                fail("This device has no camera");
                return;
            }
            CameraCharacteristics about = manager.getCameraCharacteristics(id);
            Integer sensor = about.get(CameraCharacteristics.SENSOR_ORIENTATION);
            turn = sensor == null ? 90 : sensor;
            StreamConfigurationMap map = about.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
            // about 1280 x 720: enough for the code, and little to look through
            Size best = null;
            for (Size s : map.getOutputSizes(ImageFormat.YUV_420_888))
                if (best == null || far(s) < far(best))
                    best = s;
            size = best;
            if (size == null) {
                fail("The camera cannot be used now");
                return;
            }
            fit();
            view.getHolder().setFixedSize(size.getWidth(), size.getHeight());
            run = new Run(size);
            run.opening = true;
            manager.openCamera(id, run, run.handler);
        } catch (CameraAccessException | SecurityException | IllegalArgumentException e) {
            fail("The camera cannot be used now");
            stop();
        }
    }

    private static int far(Size s) {
        return Math.abs(s.getWidth() - 1280) + 2 * Math.abs(s.getHeight() - 720);
    }

    /**
     * The camera from its opening to its closing, on a thread of its own, on which all of this runs
     * but end(). It may be given up while it is still being opened: then it is closed as it comes.
     */
    private class Run extends CameraDevice.StateCallback {
        final HandlerThread thread = new HandlerThread("codes");
        final Handler handler;
        final ImageReader reader;
        final Surface picture = view.getHolder().getSurface();
        CameraDevice camera;
        volatile boolean opening, ended;

        Run(Size size) {
            thread.start();
            handler = new Handler(thread.getLooper());
            reader = ImageReader.newInstance(size.getWidth(), size.getHeight(), ImageFormat.YUV_420_888, 2);
            reader.setOnImageAvailableListener(this::look, handler);
        }

        void end() {
            ended = true;
            final CountDownLatch closed = new CountDownLatch(1);
            handler.post(() -> {
                if (camera != null)
                    camera.close();
                camera = null;
                reader.close();
                if (!opening)
                    thread.quitSafely();
                closed.countDown();
            });
            try {
                closed.await(1, TimeUnit.SECONDS);  // (the picture's surface goes after this)
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }

        @Override
        public void onOpened(CameraDevice device) {
            opening = false;
            if (ended) {
                gone(device);
                return;
            }
            camera = device;
            begin(device);
        }

        @Override
        public void onDisconnected(CameraDevice device) {
            gone(device);
        }

        @Override
        public void onError(CameraDevice device, int error) {
            gone(device);
            fail("The camera cannot be used now");
        }

        private void gone(CameraDevice device) {
            opening = false;
            camera = null;
            device.close();
            if (ended)
                thread.quitSafely();
        }

        private void begin(CameraDevice device) {
            try {
                final CaptureRequest.Builder request = device.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW);
                request.addTarget(picture);
                request.addTarget(reader.getSurface());
                request.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE);
                device.createCaptureSession(Arrays.asList(picture, reader.getSurface()), new CameraCaptureSession.StateCallback() {
                    @Override
                    public void onConfigured(CameraCaptureSession session) {
                        try {
                            if (!ended)
                                session.setRepeatingRequest(request.build(), null, handler);
                        } catch (CameraAccessException | IllegalStateException e) {
                            fail("The camera cannot be used now");
                        }
                    }

                    @Override
                    public void onConfigureFailed(CameraCaptureSession session) {
                        fail("The camera cannot be used now");
                    }
                }, handler);
            } catch (CameraAccessException | IllegalStateException | IllegalArgumentException e) {
                if (!ended)
                    fail("The camera cannot be used now");
            }
        }

        private void look(ImageReader from) {
            final String link;
            try (Image image = ended ? null : from.acquireLatestImage()) {
                if (image == null)
                    return;
                Image.Plane gray = image.getPlanes()[0];
                link = read(gray.getBuffer(), image.getWidth(), image.getHeight(), gray.getRowStride());
            } catch (IllegalStateException e) {
                return;  // (closed meanwhile)
            } catch (UnsatisfiedLinkError e) {
                runOnUiThread(ScanActivity.this::finish);  // (made anew by the system, without the app behind it)
                return;
            }
            if (link != null)
                runOnUiThread(() -> take(link));
        }
    }

    private void take(String link) {
        if (over || isFinishing())
            return;
        over = true;
        Intent app = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (app != null)  // (the app is under this: that one, and no second)
            startActivity(app.setAction(Intent.ACTION_VIEW).setData(Uri.parse(link))
                    .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
        finish();
    }

    private void stop() {
        if (run != null)
            run.end();
        run = null;
    }
}
