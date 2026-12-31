package org.libsdl.app;

import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import java.nio.charset.StandardCharsets;
import org.meo.workbench.BuildConfig;

// Keep marked text out of SDL's committed-text diff until the IME accepts it.
public final class WorkbenchActivity extends SDLActivity {
    static native int editor();
    static native void marked(int ticket, byte[] utf8);

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mLayout == null) return;
        mTextEdit = new SDLDummyEdit(this) {
            @Override public InputConnection onCreateInputConnection(EditorInfo attrs) {
                attrs.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_AUTO_CORRECT;
                attrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
                ic = new Composition(this);
                if (BuildConfig.CHECKS && getIntent().getBooleanExtra("WB_MARK", false)) {
                    getIntent().removeExtra("WB_MARK");
                    InputConnection target = ic;
                    post(() -> {
                        if (ic == target && editor() != 0) {
                            target.setComposingText("e", 1);
                            target.commitText("\u00e9", 1);
                        }
                    });
                }
                return ic;
            }
        };
        mTextEdit.setVisibility(View.GONE);
        mLayout.addView(mTextEdit, 0, 0);
    }

    // Predictive Back may dismiss the IME without delivering a KeyEvent
    // to SDL. A tap can then return to the still-focused connection.
    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        boolean handled = super.dispatchTouchEvent(event);
        if (event.getActionMasked() == MotionEvent.ACTION_UP && mTextEdit != null
                && mTextEdit.hasFocus() && editor() != 0) {
            WindowInsets insets = mTextEdit.getRootWindowInsets();
            if (insets != null && !insets.isVisible(WindowInsets.Type.ime())) {
                getSystemService(InputMethodManager.class).showSoftInput(mTextEdit, 0);
            }
        }
        return handled;
    }

    private static final class Composition extends SDLInputConnection {
        private final int ticket;
        private boolean pending;
        Composition(View view) {
            super(view, true);
            ticket = editor();
        }
        @Override protected void updateText() {
            if (ticket == 0 || ticket != editor()) return;
            Editable value = getEditable();
            int start = getComposingSpanStart(value);
            int end = getComposingSpanEnd(value);
            if (start >= 0 && end > start) {
                pending = true;
                marked(ticket, value.subSequence(start, end).toString().getBytes(StandardCharsets.UTF_8));
                return;
            }
            if (pending) marked(ticket, new byte[0]);
            pending = false;
            super.updateText();
        }
        @Override public boolean finishComposingText() {
            boolean ok = super.finishComposingText();
            if (ok) updateText();
            return ok;
        }
    }
}
