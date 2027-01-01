import android.view.KeyEvent;

import com.nativeruntimetest.GamepadMapper;
import com.nativeruntimetest.NativeInput;

public final class GamepadMapperTest {
    private static int failures = 0;

    private static void check(boolean condition, String message) {
        if (condition) {
            System.out.println("PASS: " + message);
        } else {
            System.out.println("FAIL: " + message);
            failures++;
        }
    }

    private static void checkBit(String name, int keyCode, int expected) {
        int bit = GamepadMapper.buttonBit(keyCode);
        check(bit == expected, name + " -> 0x" + Integer.toHexString(expected));
    }

    public static void main(String[] args) {
        check(NativeInput.BTN_UP == (1 << 0), "NativeInput.BTN_UP value");
        check(NativeInput.BTN_DOWN == (1 << 1), "NativeInput.BTN_DOWN value");
        check(NativeInput.BTN_LEFT == (1 << 2), "NativeInput.BTN_LEFT value");
        check(NativeInput.BTN_RIGHT == (1 << 3), "NativeInput.BTN_RIGHT value");
        check(NativeInput.BTN_CROSS == (1 << 4), "NativeInput.BTN_CROSS value");
        check(NativeInput.BTN_CIRCLE == (1 << 5), "NativeInput.BTN_CIRCLE value");
        check(NativeInput.BTN_SQUARE == (1 << 6), "NativeInput.BTN_SQUARE value");
        check(NativeInput.BTN_TRIANGLE == (1 << 7), "NativeInput.BTN_TRIANGLE value");
        check(NativeInput.BTN_L1 == (1 << 8), "NativeInput.BTN_L1 value");
        check(NativeInput.BTN_R1 == (1 << 9), "NativeInput.BTN_R1 value");
        check(NativeInput.BTN_START == (1 << 10), "NativeInput.BTN_START value");
        check(NativeInput.BTN_SELECT == (1 << 11), "NativeInput.BTN_SELECT value");

        checkBit("DPAD_UP", KeyEvent.KEYCODE_DPAD_UP, NativeInput.BTN_UP);
        checkBit("DPAD_DOWN", KeyEvent.KEYCODE_DPAD_DOWN, NativeInput.BTN_DOWN);
        checkBit("DPAD_LEFT", KeyEvent.KEYCODE_DPAD_LEFT, NativeInput.BTN_LEFT);
        checkBit("DPAD_RIGHT", KeyEvent.KEYCODE_DPAD_RIGHT, NativeInput.BTN_RIGHT);
        checkBit("BUTTON_A", KeyEvent.KEYCODE_BUTTON_A, NativeInput.BTN_CROSS);
        checkBit("BUTTON_B", KeyEvent.KEYCODE_BUTTON_B, NativeInput.BTN_CIRCLE);
        checkBit("BUTTON_X", KeyEvent.KEYCODE_BUTTON_X, NativeInput.BTN_SQUARE);
        checkBit("BUTTON_Y", KeyEvent.KEYCODE_BUTTON_Y, NativeInput.BTN_TRIANGLE);
        checkBit("BUTTON_L1", KeyEvent.KEYCODE_BUTTON_L1, NativeInput.BTN_L1);
        checkBit("BUTTON_R1", KeyEvent.KEYCODE_BUTTON_R1, NativeInput.BTN_R1);
        checkBit("BUTTON_START", KeyEvent.KEYCODE_BUTTON_START, NativeInput.BTN_START);
        checkBit("BUTTON_SELECT", KeyEvent.KEYCODE_BUTTON_SELECT, NativeInput.BTN_SELECT);
        checkBit("KEY_W", KeyEvent.KEYCODE_W, NativeInput.BTN_UP);
        checkBit("KEY_S", KeyEvent.KEYCODE_S, NativeInput.BTN_DOWN);
        checkBit("KEY_A", KeyEvent.KEYCODE_A, NativeInput.BTN_LEFT);
        checkBit("KEY_D", KeyEvent.KEYCODE_D, NativeInput.BTN_RIGHT);
        checkBit("ENTER", KeyEvent.KEYCODE_ENTER, NativeInput.BTN_START);
        checkBit("ESCAPE", KeyEvent.KEYCODE_ESCAPE, NativeInput.BTN_SELECT);

        GamepadMapper mapper = new GamepadMapper();
        check(mapper.mask() == 0, "initial mask is zero");

        int mask = mapper.onKeyDown(KeyEvent.KEYCODE_BUTTON_A);
        check(mask == NativeInput.BTN_CROSS, "hold BUTTON_A sets CROSS");
        mask = mapper.onKeyDown(KeyEvent.KEYCODE_DPAD_UP);
        check(mask == (NativeInput.BTN_CROSS | NativeInput.BTN_UP), "second held button adds UP");
        mask = mapper.onKeyDown(KeyEvent.KEYCODE_W);
        check(mask == (NativeInput.BTN_CROSS | NativeInput.BTN_UP), "same direction key is idempotent");
        mask = mapper.onKeyDown(KeyEvent.KEYCODE_BUTTON_L1);
        check(mask == (NativeInput.BTN_CROSS | NativeInput.BTN_UP | NativeInput.BTN_L1),
                "third held button adds L1");

        mask = mapper.onKeyUp(KeyEvent.KEYCODE_BUTTON_A);
        check(mask == (NativeInput.BTN_UP | NativeInput.BTN_L1), "release BUTTON_A clears CROSS only");
        mask = mapper.onKeyUp(KeyEvent.KEYCODE_DPAD_UP);
        check(mask == NativeInput.BTN_L1, "release DPAD_UP clears UP");
        check(GamepadMapper.buttonBit(999999) == 0, "unknown keycode maps to zero");
        mask = mapper.onKeyDown(999999);
        check(mask == NativeInput.BTN_L1, "unknown keydown leaves mask unchanged");
        mask = mapper.onKeyUp(999999);
        check(mask == NativeInput.BTN_L1, "unknown keyup leaves mask unchanged");

        mapper.clear();
        check(mapper.mask() == 0, "clear resets mask to zero");

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}
