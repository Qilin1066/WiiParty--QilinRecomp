package io.github.qilin1066.wiiparty;

// Another window keeps the focus and the game is played all the same: told, once, that it is in front (PhoneRules).
public final class PhoneRulesTest {
    private static void check(boolean good, String what) {
        if (!good) throw new AssertionError(what);
    }
    public static void main(String[] args) {
        PhoneRules.Focus focus = new PhoneRules.Focus();
        check(!focus.input(), "in front from the start: nothing to tell");
        focus.system(false);
        check(focus.input() && !focus.input(), "a touch while a panel has the focus: told, once");
        focus.system(false);
        check(focus.input(), "the focus lost again: told again");
        focus.system(false); focus.system(true);
        check(!focus.input(), "Android gave the focus back itself");
        System.out.println("PhoneRulesTest: passed");
    }
}
