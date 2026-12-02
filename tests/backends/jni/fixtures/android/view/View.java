package android.view;

// Host-JVM fixture only; invalidation counts requests, not rendered frames.
public final class View {
    public int width = 640;
    public int height = 480;
    public boolean throwWidth;
    public boolean throwHeight;
    public boolean throwInvalidate;
    public int widthCalls;
    public int heightCalls;
    public int invalidateCalls;

    public int getWidth() {
        ++widthCalls;
        if (throwWidth) throw new IllegalStateException("fixture width failure");
        return width;
    }

    public int getHeight() {
        ++heightCalls;
        if (throwHeight) throw new IllegalStateException("fixture height failure");
        return height;
    }

    public void invalidate() {
        ++invalidateCalls;
        if (throwInvalidate) throw new IllegalStateException("fixture invalidate failure");
    }
}
