package com.nativeruntimetest;

import android.content.Context;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Android glue for {@link StandbyRepair}: reuses read-only {@link SafTree} to
 * open only the allowlisted relative paths from the user-selected tree.
 * Must be called on a background thread; performs no persistent grant changes.
 */
public final class StandbyRepairAndroid {
    private StandbyRepairAndroid() {
    }

    public static StandbyRepair.Result repair(Context ctx, Uri treeUri, File dataDir,
                                              AtomicBoolean cancelled) {
        int missing = StandbyRepair.countMissing(dataDir);
        if (ctx == null || treeUri == null) {
            return new StandbyRepair.Result(StandbyRepair.Status.ERROR,
                    missing, 0, missing, "Папка не выбрана");
        }
        final SafTree tree;
        try {
            tree = new SafTree(ctx.getContentResolver(), treeUri);
        } catch (RuntimeException e) {
            return new StandbyRepair.Result(StandbyRepair.Status.ERROR,
                    missing, 0, missing, "Нет доступа к выбранной папке");
        }
        return StandbyRepair.repair(new StandbyRepair.Source() {
            @Override
            public InputStream open(String relativePath) throws IOException {
                ParcelFileDescriptor pfd = tree.openRead(relativePath);
                return new ParcelFileDescriptor.AutoCloseInputStream(pfd);
            }
        }, dataDir, cancelled);
    }
}
