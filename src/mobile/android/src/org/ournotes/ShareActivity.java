package org.ournotes;

import android.app.Activity;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;

import androidx.core.content.FileProvider;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/**
 * PDFs that other apps share, or open, with OurNotes: into its inbox (see Adder), then the app.
 * Links into the library that they open: to the app.
 * And the other way: a PDF of OurNotes given to another app.
 */
public class ShareActivity extends Activity {
    private int coming;  // intents whose files are being copied

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        receive(getIntent());
    }

    @Override
    protected void onNewIntent(Intent intent) {  // (another one while the first is copied)
        super.onNewIntent(intent);
        receive(intent);
    }

    // A link into the library: the app gets it as an intent of its own, which Qt hands to LinkInbox.
    private boolean passOn(Intent intent) {
        Uri link = intent == null ? null : intent.getData();
        if (link == null || !"ournotes".equalsIgnoreCase(link.getScheme()))
            return false;
        Intent app = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (app != null)
            startActivity(app.setAction(Intent.ACTION_VIEW).setData(link).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP));
        if (coming == 0)
            finish();
        return true;
    }

    private void receive(Intent intent) {
        if (passOn(intent))
            return;
        final List<Uri> uris = new ArrayList<>();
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
        ++coming;
        new Thread(() -> {
            for (Uri uri : uris)
                if (uri != null && "content".equals(uri.getScheme()))
                    take(uri);
            runOnUiThread(() -> {
                if (--coming > 0 || isFinishing())
                    return;
                Intent app = getPackageManager().getLaunchIntentForPackage(getPackageName());
                if (app != null)
                    startActivity(app);
                finish();
            });
        }).start();
    }

    public static boolean send(Context context, String path) {
        try {
            Uri uri = FileProvider.getUriForFile(context, context.getPackageName() + ".qtprovider", new File(path));
            Intent send = new Intent(Intent.ACTION_SEND).setType("application/pdf").putExtra(Intent.EXTRA_STREAM, uri);
            send.setClipData(ClipData.newRawUri("", uri));  // (for the picture of it in the sheet)
            send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            Intent sheet = Intent.createChooser(send, null);
            sheet.putExtra(Intent.EXTRA_EXCLUDE_COMPONENTS,  // (not to itself)
                    new ComponentName[] {new ComponentName(context, ShareActivity.class)});
            sheet.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            context.startActivity(sheet);
            return true;
        } catch (RuntimeException e) {
            return false;
        }
    }

    private void take(Uri uri) {
        // (a folder for each: two may have one name)
        File box = new File(getFilesDir(), "inbox/" + UUID.randomUUID());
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
            box.delete();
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
