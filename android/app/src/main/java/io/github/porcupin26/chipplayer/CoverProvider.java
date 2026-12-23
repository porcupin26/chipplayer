package io.github.porcupin26.chipplayer;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;

/** Hands out the pictures of the machines, for cars that take an address and no picture. There is nothing else here. */
public class CoverProvider extends ContentProvider {
    private static File file(Context c, String name) { return new File(new File(c.getCacheDir(), "covers"), name); }

    /** The address of this picture, or null. */
    static Uri keep(Context c, String kind, Bitmap picture) {
        String name = Integer.toHexString(kind.hashCode()) + ".png";
        File to = file(c, name), part = file(c, name + ".part");
        if (!to.exists()) {
            to.getParentFile().mkdirs();
            try (FileOutputStream out = new FileOutputStream(part)) {
                picture.compress(Bitmap.CompressFormat.PNG, 100, out);
            } catch (IOException e) {
                return null;
            }
            if (!part.renameTo(to)) return null;
        }
        return Uri.parse("content://" + c.getPackageName() + ".covers/" + name);
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        String name = uri.getLastPathSegment();
        if (!"r".equals(mode) || name == null || !name.matches("[0-9a-f]{1,8}\\.png")) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file(getContext(), name), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return "image/png"; }
    @Override public Cursor query(Uri uri, String[] what, String where, String[] with, String order) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String where, String[] with) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String where, String[] with) { return 0; }
}
