package org.vo4.calculator;

import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;

public class MainActivity extends Activity {
    private static native String runCalculator();

    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        TextView text = new TextView(this);
        try {
            System.loadLibrary("calculator");
            System.loadLibrary("vo4example");
            text.setText(runCalculator());
        } catch (LinkageError error) {
            text.setText("Could not load the Vo4 library: " + error);
        }
        setContentView(text);
    }
}
