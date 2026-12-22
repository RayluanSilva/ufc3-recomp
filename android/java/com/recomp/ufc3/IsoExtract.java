package com.recomp.ufc3;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.util.ArrayList;
import java.util.List;

// Extracts an Xbox 360 disc image (.iso) into a folder: the same layout as a folder dump (default.xex, DAT/, ...), the
// one the game runs from. Reads the disc's own file system (XDVDFS / GDFX), little-endian, 2048-byte sectors:
//   - the game partition starts at one of a few offsets: 0 for an XISO (extract-xiso / make_xiso), 0xFD90000 for a full
//     XGD2 disc image (redump, with the video partition), 0x2080000 for XGD3 - the same list as the SDK's
//     disc_image_device.cpp, which also reads the .iso directly;
//   - sector 32 of the partition: "MICROSOFT*XBOX*MEDIA", root table sector (u32), root table size (u32);
//   - a table is a binary tree of entries: left (u16, in 4-byte units), right (u16), sector (u32), size (u32),
//     attributes (u8, 0x10 = folder), name length (u8), name. 0xFFFF entries are padding.
// Files go to dst/.extracting first and are moved into dst at the end, so an interrupted run leaves no half game.
final class IsoExtract {
    interface Progress { void at(long done, long total, String file); }

    static final class Cancelled extends IOException { Cancelled() { super("cancelado"); } }

    private static final long SECTOR = 2048;
    private static final long[] OFFSETS = {0x00000000L, 0x0000FB20L, 0x00020600L, 0x02080000L, 0x0FD90000L};
    private static final String MAGIC = "MICROSOFT*XBOX*MEDIA";

    private static final class Item {
        final String path; final long offset, size; final boolean dir;
        Item(String path, long offset, long size, boolean dir) { this.path = path; this.offset = offset; this.size = size; this.dir = dir; }
    }

    private final FileChannel ch;
    private final long imageSize;
    private long gameOffset = -1;
    private final List<Item> items = new ArrayList<>();
    private int tables;

    IsoExtract(FileChannel ch) throws IOException {
        this.ch = ch;
        this.imageSize = ch.size();
    }

    // true when the image holds an Xbox 360 file system (fills the file list).
    boolean open() throws IOException {
        for (long off : OFFSETS) {
            long vd = off + 32 * SECTOR;
            if (vd + 28 > imageSize) continue;
            ByteBuffer b = read(vd, 28);
            byte[] m = new byte[20];
            b.get(m);
            if (!MAGIC.equals(new String(m, "US-ASCII"))) continue;
            gameOffset = off;
            long rootSector = b.getInt() & 0xFFFFFFFFL, rootSize = b.getInt() & 0xFFFFFFFFL;
            items.clear();
            readTable(off + rootSector * SECTOR, rootSize, "", 0);
            return true;
        }
        return false;
    }

    long totalBytes() { long t = 0; for (Item i : items) if (!i.dir) t += i.size; return t; }
    int fileCount() { int n = 0; for (Item i : items) if (!i.dir) n++; return n; }
    boolean has(String path) {
        for (Item i : items) if (!i.dir && i.path.equalsIgnoreCase(path)) return true;
        return false;
    }

    private void readTable(long offset, long size, String prefix, int depth) throws IOException {
        if (size == 0) return;
        if (depth > 64 || ++tables > 100000) throw new IOException(Lang.t("imagem danificada (pastas demais)"));
        if (size > 32L << 20 || offset + size > imageSize) throw new IOException(Lang.t("imagem danificada (tabela fora do arquivo)"));
        ByteBuffer t = read(offset, (int) size);
        boolean[] seen = new boolean[(int) (size / 4) + 1];
        walk(t, 0, prefix, depth, seen);
    }

    private void walk(ByteBuffer t, int ordinal, String prefix, int depth, boolean[] seen) throws IOException {
        // iterative on the right links, recursive on the left (trees are shallow; the right chain can be long)
        while (true) {
            int at = ordinal * 4;
            if (ordinal == 0xFFFF || at + 14 > t.limit() || seen[ordinal]) return;
            seen[ordinal] = true;
            int left = t.getShort(at) & 0xFFFF, right = t.getShort(at + 2) & 0xFFFF;
            if (left == 0xFFFF && right == 0xFFFF && t.getInt(at + 4) == -1) return;  // padding
            long sector = t.getInt(at + 4) & 0xFFFFFFFFL, size = t.getInt(at + 8) & 0xFFFFFFFFL;
            int attr = t.get(at + 12) & 0xFF, nameLen = t.get(at + 13) & 0xFF;
            if (at + 14 + nameLen > t.limit()) throw new IOException(Lang.t("imagem danificada (nome fora da tabela)"));
            byte[] nb = new byte[nameLen];
            for (int k = 0; k < nameLen; k++) nb[k] = t.get(at + 14 + k);
            if (left != 0) walk(t, left, prefix, depth, seen);
            String name = new String(nb, "ISO-8859-1");
            if (!name.isEmpty() && !name.equals(".") && !name.equals("..") && name.indexOf('/') < 0 && name.indexOf('\\') < 0) {
                String path = prefix.isEmpty() ? name : prefix + "/" + name;
                long dataAt = gameOffset + sector * SECTOR;
                if ((attr & 0x10) != 0) {
                    items.add(new Item(path, dataAt, size, true));
                    readTable(dataAt, size, path, depth + 1);
                } else {
                    if (dataAt + size > imageSize) throw new IOException(Lang.f("imagem incompleta: %s passa do fim do arquivo", path));
                    items.add(new Item(path, dataAt, size, false));
                }
            }
            if (right == 0) return;
            ordinal = right;
        }
    }

    // Writes every file into dst (created), through dst/.extracting. cancel is polled between 8 MB blocks.
    void extractTo(File dst, Progress p, java.util.concurrent.atomic.AtomicBoolean cancel) throws IOException {
        File tmp = new File(dst, ".extracting");
        deleteTree(tmp);
        if (!tmp.mkdirs() && !tmp.isDirectory()) throw new IOException(Lang.f("não deu para criar %s", tmp));
        long total = totalBytes(), done = 0;
        ByteBuffer buf = ByteBuffer.allocateDirect(8 << 20);
        for (Item i : items) {
            File out = new File(tmp, i.path);
            if (i.dir) { out.mkdirs(); continue; }
            File parent = out.getParentFile();
            if (parent != null) parent.mkdirs();
            try (FileOutputStream fo = new FileOutputStream(out); FileChannel oc = fo.getChannel()) {
                long pos = i.offset, left = i.size;
                while (left > 0) {
                    if (cancel != null && cancel.get()) throw new Cancelled();
                    buf.clear();
                    if (left < buf.capacity()) buf.limit((int) left);
                    int n = ch.read(buf, pos);
                    if (n <= 0) throw new IOException(Lang.f("fim inesperado da imagem em %s", i.path));
                    buf.flip();
                    while (buf.hasRemaining()) oc.write(buf);
                    pos += n; left -= n; done += n;
                    if (p != null) p.at(done, total, i.path);
                }
            }
        }
        // move the extracted top level into dst (replacing what was there under the same names)
        File[] top = tmp.listFiles();
        if (top != null) for (File f : top) {
            File to = new File(dst, f.getName());
            deleteTree(to);
            if (!f.renameTo(to)) throw new IOException(Lang.f("não deu para mover %s", f.getName()));
        }
        deleteTree(tmp);
    }

    private ByteBuffer read(long pos, int len) throws IOException {
        ByteBuffer b = ByteBuffer.allocate(len).order(ByteOrder.LITTLE_ENDIAN);
        while (b.hasRemaining()) {
            int n = ch.read(b, pos + b.position());
            if (n <= 0) throw new IOException(Lang.t("fim inesperado da imagem"));
        }
        b.flip();
        return b;
    }

    static void deleteTree(File f) {
        if (f == null || !f.exists()) return;
        File[] l = f.isDirectory() ? f.listFiles() : null;
        if (l != null) for (File c : l) deleteTree(c);
        f.delete();
    }
}
