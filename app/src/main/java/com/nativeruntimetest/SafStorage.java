package com.nativeruntimetest;

import android.content.Context;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;

public final class SafStorage {

    public static final class ValidationResult implements AutoCloseable {
        public final boolean ok;
        public final String message;

        private final PreparedMount prepared;

        ValidationResult(boolean ok, String message, PreparedMount prepared) {
            this.ok = ok;
            this.message = message;
            this.prepared = prepared;
        }

        public boolean mount() {
            if (prepared == null) {
                return false;
            }
            return prepared.mount();
        }

        @Override
        public void close() {
            if (prepared != null) {
                prepared.close();
            }
        }
    }

    public interface ValidationCallback {
        void onResult(ValidationResult result);
    }

    private static final ExecutorService VALIDATION_EXECUTOR =
            Executors.newSingleThreadExecutor();
    private static final Handler MAIN_HANDLER = new Handler(Looper.getMainLooper());

    private static final class PreparedMount implements AutoCloseable {
        private final String[] paths;
        private final int[] fds;
        private final List<ParcelFileDescriptor> pfds;
        private boolean closed;
        private boolean mounted;

        PreparedMount(List<String> pathList, List<ParcelFileDescriptor> pfdList) {
            this.paths = pathList.toArray(new String[0]);
            this.fds = new int[pfdList.size()];
            for (int i = 0; i < pfdList.size(); i++) {
                this.fds[i] = pfdList.get(i).getFd();
            }
            this.pfds = new ArrayList<>(pfdList);
        }

        boolean mount() {
            if (closed) {
                return false;
            }
            if (mounted) {
                return true;
            }
            boolean ok = NativeFiles.mount(paths, fds);
            close();
            mounted = ok;
            closed = true;
            return ok;
        }

        @Override
        public void close() {
            if (closed) {
                return;
            }
            for (ParcelFileDescriptor pfd : pfds) {
                try {
                    pfd.close();
                } catch (IOException ignored) {
                }
            }
            pfds.clear();
            closed = true;
        }
    }

    private SafStorage() {
    }

    public static void validateTree(Context context, Uri treeUri, int token,
                                    AtomicInteger currentToken,
                                    ValidationCallback callback) {
        VALIDATION_EXECUTOR.execute(() -> {
            ValidationResult prepared = validateTreeSync(context, treeUri);
            MAIN_HANDLER.post(() -> {
                if (token != currentToken.get()) {
                    prepared.close();
                    return;
                }
                ValidationResult finalResult = prepared;
                boolean mounted = false;
                if (prepared.ok) {
                    try (ValidationResult r = prepared) {
                        mounted = r.mount();
                    }
                    if (!mounted) {
                        finalResult = new ValidationResult(false,
                                "Данные совместимы, но не удалось активировать mount", null);
                    }
                } else {
                    prepared.close();
                }
                if (token != currentToken.get()) {
                    finalResult.close();
                    return;
                }
                callback.onResult(finalResult);
            });
        });
    }

    public static void shutdown() {
        VALIDATION_EXECUTOR.shutdownNow();
    }

    private static ValidationResult validateTreeSync(Context context, Uri treeUri) {
        SafTree safTree;
        try {
            safTree = new SafTree(context.getContentResolver(), treeUri);
        } catch (IllegalArgumentException e) {
            return new ValidationResult(false, "Нет доступа к выбранной папке", null);
        }

        String[] paths = DataLayout.requiredPaths();
        List<String> openedPaths = new ArrayList<>();
        List<ParcelFileDescriptor> openedPfds = new ArrayList<>();
        boolean unknownSize = false;
        try {
            for (String path : paths) {
                ParcelFileDescriptor pfd;
                try {
                    pfd = safTree.openRead(path);
                } catch (IOException e) {
                    closeAll(openedPfds);
                    openedPfds = null;
                    return new ValidationResult(false,
                            "Отсутствует или недоступен файл: " + path, null);
                }
                long size = pfd.getStatSize();
                String sizeError = DataLayout.checkSize(path, size);
                if (sizeError != null) {
                    closeQuietly(pfd);
                    closeAll(openedPfds);
                    openedPfds = null;
                    return new ValidationResult(false, sizeError, null);
                }
                if (size == -1L) {
                    unknownSize = true;
                }
                openedPaths.add(path);
                openedPfds.add(pfd);
            }
            PreparedMount prepared = new PreparedMount(openedPaths, openedPfds);
            openedPaths = null;
            openedPfds = null;

            String message = "Набор данных совместим: найдены все обязательные файлы.";
            if (unknownSize) {
                message += " Размеры некоторых файлов неизвестны; версия не подтверждена по размерам.";
            }
            return new ValidationResult(true, message, prepared);
        } catch (RuntimeException e) {
            closeAll(openedPfds);
            openedPfds = null;
            return new ValidationResult(false,
                    "Нет доступа к выбранной папке или её содержимому", null);
        } finally {
            if (openedPfds != null) {
                closeAll(openedPfds);
            }
        }
    }

    private static void closeAll(List<ParcelFileDescriptor> pfds) {
        if (pfds == null) {
            return;
        }
        for (ParcelFileDescriptor pfd : pfds) {
            try {
                pfd.close();
            } catch (IOException ignored) {
            }
        }
        pfds.clear();
    }

    private static void closeQuietly(ParcelFileDescriptor pfd) {
        if (pfd != null) {
            try {
                pfd.close();
            } catch (IOException ignored) {
            }
        }
    }
}