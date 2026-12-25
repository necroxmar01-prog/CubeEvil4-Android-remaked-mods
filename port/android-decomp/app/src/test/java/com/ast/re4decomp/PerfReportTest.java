package com.ast.re4decomp;

import static org.junit.Assert.*;

import java.io.BufferedReader;
import java.io.StringReader;
import org.junit.Test;

/** PerfReport: the log's PERF lines into the report's performance.txt. */
public class PerfReportTest {
  private static String picture(String time, String api, String run, String vertices, String battery) {
    return "12-24 " + time + ".100 RE4Core: PERF picture api=" + api + " room=r100 scale=3.0 fps60=1 shadows=0 depth=2 colour=3 "
        + "bloom=2 dof=2 light=3 game=30.0 shown=58.2 run=" + run + " run_cpu=9.0 gpu=-1.0 draws=400 draw=0.4 vertices=" + vertices
        + " rest=3.0 buffers=0.0 cpu_c=71.5 battery_c=" + battery + " charging=1 headroom=0.66\n";
  }

  private static String describe(String log) throws Exception {
    StringBuilder t = new StringBuilder();
    PerfReport.describe(t, new BufferedReader(new StringReader(log)));
    return t.toString();
  }

  @Test public void blocksOfRendererAndRoom() throws Exception {
    String t = describe("12-24 17:00:00.000 RE4Core: something else\n" + picture("17:00:05", "vulkan", "12.0", "8.8", "40.0")
        + picture("17:00:15", "vulkan", "16.0", "9.8", "41.0") + picture("17:00:25", "vulkan", "14.0", "9.0", "42.0")
        + "12-24 17:00:26.000 PERF core ms=33.3 core_cpu=19.7 wait=0.2 idle=12.6 vertices=402082 kept=300000 kept_mb=11.0 "
        + "convert=6.1 threads=3\n" + picture("17:01:05", "opengl", "11.0", "0.6", "-1.0"));
    assertTrue(t, t.contains("api=vulkan room=r100 scale=3.0"));
    assertTrue(t, t.contains("(3 samples)"));
    assertTrue(t, t.contains("render thread: 14.0 (16.0)"));
    assertTrue(t, t.contains("GPU unknown"));
    assertTrue("the largest part first", t.indexOf("vertices handed over 9.0 (9.8)") < t.indexOf("the rest 3.0 (3.0)"));
    assertTrue(t, t.contains("kept from the picture before 300000 (300000)"));
    assertTrue(t, t.contains("battery 41.0 (42.0) C"));
    assertTrue(t, t.contains("charging in 3 of 3"));
    assertTrue(t, t.contains("api=opengl"));
    assertTrue(t, t.contains("battery unknown C"));
    assertTrue(t, t.contains("17:01:05  opengl  r100"));
  }

  @Test public void nothingPlayed() throws Exception {
    assertTrue(describe("12-24 17:00:00.000 RE4Core: hello\n").contains("no figures"));
  }
}
