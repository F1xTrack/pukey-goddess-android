package com.nativeruntimetest;

import android.view.KeyEvent;

/**
 * Pure mapping from Android KeyEvent key codes (gamepad, keyboard) to
 * NativeInput.BTN_* bits and tracking of the currently pressed mask.
 */
public final class GamepadMapper {
    private int mask;

    public int mask() {
        return mask;
    }

    public void clear() {
        mask = 0;
    }

    public static int buttonBit(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_UP:
            case KeyEvent.KEYCODE_W:
                return NativeInput.BTN_UP;
            case KeyEvent.KEYCODE_DPAD_DOWN:
            case KeyEvent.KEYCODE_S:
                return NativeInput.BTN_DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT:
            case KeyEvent.KEYCODE_A:
                return NativeInput.BTN_LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT:
            case KeyEvent.KEYCODE_D:
                return NativeInput.BTN_RIGHT;
            case KeyEvent.KEYCODE_BUTTON_A:
                return NativeInput.BTN_CROSS;
            case KeyEvent.KEYCODE_BUTTON_B:
                return NativeInput.BTN_CIRCLE;
            case KeyEvent.KEYCODE_BUTTON_X:
                return NativeInput.BTN_SQUARE;
            case KeyEvent.KEYCODE_BUTTON_Y:
                return NativeInput.BTN_TRIANGLE;
            case KeyEvent.KEYCODE_BUTTON_L1:
                return NativeInput.BTN_L1;
            case KeyEvent.KEYCODE_BUTTON_R1:
                return NativeInput.BTN_R1;
            case KeyEvent.KEYCODE_BUTTON_START:
            case KeyEvent.KEYCODE_ENTER:
                return NativeInput.BTN_START;
            case KeyEvent.KEYCODE_BUTTON_SELECT:
            case KeyEvent.KEYCODE_ESCAPE:
                return NativeInput.BTN_SELECT;
            default:
                return 0;
        }
    }

    /** Adds the bit for keyCode to the held mask; unknown keys change nothing. */
    public int onKeyDown(int keyCode) {
        int bit = buttonBit(keyCode);
        if (bit != 0) {
            mask |= bit;
        }
        return mask;
    }

    /** Removes the bit for keyCode from the held mask; unknown keys change nothing. */
    public int onKeyUp(int keyCode) {
        int bit = buttonBit(keyCode);
        if (bit != 0) {
            mask &= ~bit;
        }
        return mask;
    }
}
