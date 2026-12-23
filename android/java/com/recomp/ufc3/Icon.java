package com.recomp.ufc3;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;

// The launcher's line icons, drawn on a 24 x 24 grid (the APK has no drawable resources).
final class Icon extends Drawable {
    static final int HOME = 0, DISC = 1, SCREEN = 2, PAD = 3, BOX = 4, SAVE = 5, MOD = 6, UPDATE = 7, PLAY = 8, LEAF = 9;

    private final int kind, size;
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG), fill = new Paint(Paint.ANTI_ALIAS_FLAG);

    Icon(int kind, int color, int sizePx) {
        this.kind = kind;
        size = sizePx;
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeWidth(1.8f);
        line.setStrokeCap(Paint.Cap.ROUND);
        line.setStrokeJoin(Paint.Join.ROUND);
        line.setColor(color);
        fill.setColor(color);
    }

    @Override public int getIntrinsicWidth() { return size; }
    @Override public int getIntrinsicHeight() { return size; }
    @Override public void setAlpha(int a) { line.setAlpha(a); fill.setAlpha(a); }
    @Override public void setColorFilter(ColorFilter f) { line.setColorFilter(f); fill.setColorFilter(f); }
    @Override @SuppressWarnings("deprecation") public int getOpacity() { return PixelFormat.TRANSLUCENT; }

    // x, y pairs joined by lines
    private static Path poly(boolean close, float... p) {
        Path a = new Path();
        a.moveTo(p[0], p[1]);
        for (int i = 2; i < p.length; i += 2) a.lineTo(p[i], p[i + 1]);
        if (close) a.close();
        return a;
    }

    @Override
    public void draw(Canvas c) {
        c.save();
        c.translate(getBounds().left, getBounds().top);
        c.scale(getBounds().width() / 24f, getBounds().height() / 24f);
        switch (kind) {
            case HOME:
                c.drawPath(poly(false, 3.5f, 11, 12, 4, 20.5f, 11), line);
                c.drawPath(poly(false, 5.5f, 9.5f, 5.5f, 20, 18.5f, 20, 18.5f, 9.5f), line);
                break;
            case DISC:
                c.drawCircle(12, 12, 8.5f, line);
                c.drawCircle(12, 12, 2.2f, line);
                break;
            case SCREEN:
                c.drawRoundRect(new RectF(3, 4.5f, 21, 16.5f), 2, 2, line);
                c.drawLine(8.5f, 20, 15.5f, 20, line);
                break;
            case PAD:
                c.drawRoundRect(new RectF(2.5f, 6.5f, 21.5f, 17.5f), 5.5f, 5.5f, line);
                c.drawLine(8, 10, 8, 14, line);
                c.drawLine(6, 12, 10, 12, line);
                c.drawCircle(15.2f, 13.2f, 1.2f, fill);
                c.drawCircle(17.6f, 10.8f, 1.2f, fill);
                break;
            case BOX:
                c.drawPath(poly(true, 12, 3.5f, 20, 7.8f, 20, 16.2f, 12, 20.5f, 4, 16.2f, 4, 7.8f), line);
                c.drawPath(poly(false, 4, 7.8f, 12, 12, 20, 7.8f), line);
                c.drawLine(12, 12, 12, 20.5f, line);
                break;
            case SAVE:
                c.drawPath(poly(true, 4, 4, 16.5f, 4, 20, 7.5f, 20, 20, 4, 20), line);
                c.drawPath(poly(false, 8, 4, 8, 9, 15, 9, 15, 4), line);
                c.drawPath(poly(false, 7.5f, 20, 7.5f, 13.5f, 16.5f, 13.5f, 16.5f, 20), line);
                break;
            case MOD:  // three layers
                c.drawPath(poly(true, 12, 3.5f, 20.5f, 8, 12, 12.5f, 3.5f, 8), line);
                c.drawPath(poly(false, 3.5f, 12, 12, 16.5f, 20.5f, 12), line);
                c.drawPath(poly(false, 3.5f, 16, 12, 20.5f, 20.5f, 16), line);
                break;
            case UPDATE:
                c.drawLine(12, 4, 12, 14.5f, line);
                c.drawPath(poly(false, 7.5f, 10.5f, 12, 15, 16.5f, 10.5f), line);
                c.drawLine(5, 19.5f, 19, 19.5f, line);
                break;
            case PLAY:
                c.drawPath(poly(true, 7.5f, 5, 18.5f, 12, 7.5f, 19), fill);
                c.drawPath(poly(true, 7.5f, 5, 18.5f, 12, 7.5f, 19), line);
                break;
            case LEAF: {
                Path p = new Path();
                p.moveTo(5, 19);
                p.cubicTo(3, 9, 10, 4, 20, 4);
                p.cubicTo(20.5f, 14, 15, 20.5f, 7.5f, 17);
                c.drawPath(p, line);
                c.drawLine(5, 19, 13, 11, line);
                break;
            }
            default:
                break;
        }
        c.restore();
    }
}
