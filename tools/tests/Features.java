public class Features {
  int x;
  int y;
  static int g = 5;
  Features(int x, int y) { this.x = x; this.y = y; }
  int sum() { return x + y; }
  void scale(int k) { this.x = x * k; this.y = y * k; }
  public static void main(String[] args) {
    double a = 1.5;
    double b = 2.25;
    double c = a + b * 2.0;
    System.out.println(c);
    System.out.println(c / 4.0);
    System.out.println((int) c);
    float f = 3.0f;
    System.out.println(f + 0.5f);
    String s = "Hello";
    System.out.println(s.length());
    System.out.println(s.equals("Hello"));
    System.out.println(s + ", " + "world!");
    StringBuilder sb = new StringBuilder();
    sb.append("n=").append(42).append(" x=").append(1.25);
    System.out.println(sb.toString());
    Features p = new Features(3, 4);
    System.out.println(p.sum());
    p.scale(10);
    System.out.println(p.x);
    System.out.println(p.y);
    int m = (5 & 3) | (1 << 4) ^ 2;
    System.out.println(m);
    System.out.println(g);
    g = g + 1;
    System.out.println(g);
  }
}
