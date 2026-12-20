public class Hello {
  static int fib(int n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
  }
  static int sum(int n) {
    int s = 0;
    for (int i = 1; i <= n; i++) s = s + i;
    return s;
  }
  public static void main(String[] args) {
    System.out.println("Hello from Java bytecode!");
    System.out.print("fib(10) = ");
    System.out.println(fib(10));
    System.out.println(sum(100));
  }
}
