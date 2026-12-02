package android.app;

// Host-JVM fixture only; this is not Android's Activity implementation.
public final class Activity {
    public String packageName = "org.javaless.jnifixture";
    public android.view.Window window = new android.view.Window();
    public boolean throwPackage;
    public boolean throwWindow;
    public boolean throwFinish;
    public int packageCalls;
    public int windowCalls;
    public int finishCalls;

    public String getPackageName() {
        ++packageCalls;
        if (throwPackage) throw new IllegalStateException("fixture package failure");
        return packageName;
    }

    public android.view.Window getWindow() {
        ++windowCalls;
        if (throwWindow) throw new IllegalStateException("fixture window failure");
        return window;
    }

    public void finish() {
        ++finishCalls;
        if (throwFinish) throw new IllegalStateException("fixture finish failure");
    }
}
