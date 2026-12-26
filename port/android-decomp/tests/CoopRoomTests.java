package com.ast.re4decomp;
import java.io.IOException;
import java.util.*;

/** CoopRoom (two players meet by a short code) with a server made here, no network: javac CoopRoom.java and this, then run. */
public class CoopRoomTests {
  static int n; static void ok(boolean b, String w){ n++; if(!b) throw new AssertionError(w);}
  static class Hub { Map<String,String[]> r=new HashMap<>(); int calls,seq; boolean down; String[] codes={"K7M4PX","ABC234","ZZZ999"};
    CoopRoom.Server at(String who){ return new CoopRoom.Server(){
      void up() throws IOException { calls++; if(down) throw new IOException("down"); }
      public String open(String l) throws IOException { up(); String c=codes[seq++]; r.put(c,new String[]{l,"",who,""}); return c; }
      public String enter(String c,String l) throws IOException { up(); String[] x=r.get(c); if(x==null) throw new CoopRoom.No("no-room"); if(!x[3].isEmpty()&&!x[3].equals(who)) throw new CoopRoom.No("room-full"); x[1]=l;x[3]=who; return x[0]; }
      public String keep(String c,String l) throws IOException { up(); String[] x=r.get(c); if(x==null) throw new CoopRoom.No("no-room"); boolean h=x[2].equals(who); x[h?0:1]=l; return x[h?1:0]; }
      public void leave(String c) throws IOException { up(); String[] x=r.get(c); if(x==null) return; if(x[2].equals(who)) r.remove(c); else {x[1]="";x[3]="";} }
    };}}
  static class N implements CoopRoom.Net { String l=""; boolean t; List<String> c=new ArrayList<>(); public String link(){return l;} public boolean call(String x){c.add(x);return true;} public boolean together(){return t;} }
  public static void main(String[] a){
    ok(CoopRoom.normal(" k7m-4px\n").equals("K7M4PX"),"n"); ok(CoopRoom.normal("K7M4P").isEmpty(),"short"); ok(CoopRoom.normal("K7M4PO").isEmpty(),"O"); ok(CoopRoom.normal(null).isEmpty(),"null"); ok(CoopRoom.pretty("K7M4PX").equals("K7M-4PX"),"p");
    Hub h=new Hub(); N na=new N(), nb=new N(); ArrayDeque<Runnable> q=new ArrayDeque<>();
    CoopRoom A=new CoopRoom(h.at("a"),na,Runnable::run,Runnable::run), B=new CoopRoom(h.at("b"),nb,Runnable::run,Runnable::run);
    A.host(); A.tick(0); ok(h.calls==0,"no address yet"); na.l="CE4-A"; A.tick(1000); ok(A.code().equals("K7M4PX"),"open");
    A.tick(1500); ok(h.calls==1,"pause"); ok(!B.join("hola"),"bad"); ok(B.join("k7m 4px"),"join"); nb.l="CE4-B"; B.tick(3000); ok(B.in()&&nb.c.equals(Arrays.asList("CE4-A")),"b calls a");
    A.tick(3100); ok(na.c.equals(Arrays.asList("CE4-B")),"a calls b"); nb.l="CE4-B2"; B.tick(5100); A.tick(5200); ok(na.c.size()==2&&na.c.get(1).equals("CE4-B2"),"new address"); A.tick(7300); ok(na.c.size()==2,"once");
    na.t=nb.t=true; A.tick(9400); int k=h.calls; A.tick(30000); ok(h.calls==k,"seldom when together"); A.tick(70000); ok(h.calls==k+1,"kept");
    N nc=new N(); nc.l="CE4-C"; CoopRoom C=new CoopRoom(h.at("c"),nc,Runnable::run,Runnable::run); C.join("K7M4PX"); C.tick(0); ok(C.problem().equals("room-full")&&C.role()==0,"full"); C.join("ABC234"); C.tick(1); ok(C.problem().equals("no-room"),"none");
    na.t=nb.t=false; B.stop(); ok(h.r.get("K7M4PX")[1].isEmpty(),"left"); C.join("K7M4PX"); C.tick(2); ok(C.in(),"second guest"); A.tick(200000); ok(na.c.get(2).equals("CE4-C"),"a calls c");
    h.r.clear(); A.tick(300000); ok(A.code().isEmpty(),"ran out"); A.tick(400000); ok(A.code().equals("ABC234"),"new room"); C.tick(500000); ok(C.problem().equals("no-room"),"closed");
    h.down=true; A.tick(500000); ok(A.offline()&&A.code().equals("ABC234"),"offline"); h.down=false; A.tick(506000); ok(!A.offline(),"back"); A.stop(); ok(h.r.isEmpty()&&A.role()==0,"closed room");
    CoopRoom D=new CoopRoom(h.at("d"),na,q::add,Runnable::run); D.host(); D.tick(0); D.stop(); while(!q.isEmpty()) q.poll().run(); ok(h.r.isEmpty()&&D.code().isEmpty(),"stopped while opening");
    System.out.println("CoopRoom: "+n+" ok");
  }
}
