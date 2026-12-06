package com.ast.re4decomp;

import static org.junit.Assert.*;

import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;
import org.junit.Test;

/** (Mods, 05.12.2026) The remake layout's map on L1 + Y: a chord, and saved remake layouts get it. */
public class ActionMapChordTest {
  private static int press(ActionMap m, int... codes) {
    Set<Integer> held = new HashSet<>();
    for (int c : codes) held.add(c);
    return m.buttons(held::contains);
  }

  @Test public void remakeMapIsL1PlusY() {
    ActionMap m = ActionMap.remake(ActionMap.KIND_CONTROLLER);
    assertArrayEquals(new int[] {CoreInput.KEYCODE_BUTTON_L1, CoreInput.KEYCODE_BUTTON_Y}, m.keys(ActionMap.MAP));
    assertTrue(m.chord(ActionMap.MAP));
    assertFalse(ActionMap.defaults(ActionMap.KIND_CONTROLLER).chord(ActionMap.MAP));
  }

  @Test public void chordPressesOnlyTheMap() {
    ActionMap m = ActionMap.remake(ActionMap.KIND_CONTROLLER);
    assertEquals(CoreInput.GC_Y, press(m, CoreInput.KEYCODE_BUTTON_Y));
    assertEquals(CoreInput.GC_L, press(m, CoreInput.KEYCODE_BUTTON_L1));
    assertEquals(CoreInput.GC_Z, press(m, CoreInput.KEYCODE_BUTTON_L1, CoreInput.KEYCODE_BUTTON_Y));
    // a key besides the chord still counts (A: the action)
    assertEquals(CoreInput.GC_Z | CoreInput.GC_A,
        press(m, CoreInput.KEYCODE_BUTTON_L1, CoreInput.KEYCODE_BUTTON_Y, CoreInput.KEYCODE_BUTTON_A));
  }

  @Test public void encodedRoundTrip() {
    ActionMap m = ActionMap.remake(ActionMap.KIND_CONTROLLER);
    assertEquals(m, ActionMap.decode(ActionMap.KIND_CONTROLLER, m.encode()));
  }

  @Test public void savedRemakeWithoutMapGetsIt() {
    String text = ActionMap.remake(ActionMap.KIND_CONTROLLER).encode()
        .replace("13=" + CoreInput.KEYCODE_BUTTON_L1 + "+" + CoreInput.KEYCODE_BUTTON_Y, "13=");
    assertTrue(text.contains("13=;") || text.endsWith("13="));
    ActionMap m = ActionMap.decode(ActionMap.KIND_CONTROLLER, text);
    assertTrue(m.isRemake());
  }

  @Test public void changedLayoutKeepsItsEmptyMap() {
    ActionMap r = ActionMap.remake(ActionMap.KIND_CONTROLLER);
    ActionMap m = r.assign(ActionMap.ASHLEY, new int[] {CoreInput.KEYCODE_BUTTON_R1});
    assertNotNull(m);
    String text = m.encode().replace("13=" + CoreInput.KEYCODE_BUTTON_L1 + "+" + CoreInput.KEYCODE_BUTTON_Y, "13=");
    ActionMap d = ActionMap.decode(ActionMap.KIND_CONTROLLER, text);
    assertEquals(0, d.keys(ActionMap.MAP).length);
    assertFalse(Arrays.equals(r.keys(ActionMap.ASHLEY), d.keys(ActionMap.ASHLEY)));
  }
}
