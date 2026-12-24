package org.ournotes;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/** PDFs that other apps share, or open, with OurNotes: into its inbox (see Adder), then the app. */
public class ShareActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        final List<Uri> uris = new ArrayList<>();
        Intent intent = getIntent();
        if (intent != null) {
            if (Intent.ACTION_SEND_MULTIPLE.equals(intent.getAction())) {
                List<Uri> all = intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
                if (all != null)
                    uris.addAll(all);
            } else if (Intent.ACTION_SEND.equals(intent.getAction())) {
                uris.add((Uri) intent.getParcelableExtra(Intent.EXTRA_STREAM));
            } else {
                uris.add(intent.getData());
            }
        }
        new Thread(() -> {
            for (Uri uri : uris)
                if (uri != null && "content".equals(uri.getScheme()))
                    take(uri);
            runOnUiThread(() -> {
                Intent app = getPackageManager().getLaunchIntentForPackage(getPackageName());
                if (app != null)
                    startActivity(app);
                finish();
            });
        }).start();
    }

    private void take(Uri uri) {
        File box = new File(getFilesDir(), "inbox");
        box.mkdirs();
        String name = nameOf(uri).replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]", "_");
        if (!name.toLowerCase().endsWith(".pdf"))
            name += ".pdf";
        if (name.startsWith("."))
            name = "_" + name;
        File part = new File(box, name + ".part");
        try (InputStream in = getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(part)) {
            byte[] buffer = new byte[1 << 16];
            for (int n; (n = in.read(buffer)) > 0;)
                out.write(buffer, 0, n);
        } catch (Exception e) {
            part.delete();
            return;
        }
        part.renameTo(new File(box, name));
    }

    private String nameOf(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null)
                return c.getString(0);
        } catch (Exception e) {
            // (no name told)
        }
        String last = uri.getLastPathSegment();
        return last == null ? "Document" : last;
    }
}
