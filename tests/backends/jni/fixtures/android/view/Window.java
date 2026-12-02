package android.view;

// Host-JVM fixture only; deliberately exposes control fields for the native test.
public final class Window {
    public View decorView = new View();
    public boolean throwDecor;
    public int decorCalls;

    public View getDecorView() {
        ++decorCalls;
        if (throwDecor) throw new IllegalStateException("fixture decor failure");
        return decorView;
    }
}
