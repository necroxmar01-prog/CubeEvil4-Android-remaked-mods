package com.ast.re4decomp;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/** A folder of the system's picker (ACTION_OPEN_DOCUMENT_TREE) and what is in it, for InstallCopy. */
final class DocumentNode implements InstallCopy.Node {
  private final ContentResolver resolver;
  private final Uri tree;
  private final String id, name;
  private final boolean folder;
  private final long size;
  private List<InstallCopy.Node> kids;

  private DocumentNode(ContentResolver resolver, Uri tree, String id, String name, boolean folder, long size) {
    this.resolver = resolver;
    this.tree = tree;
    this.id = id;
    this.name = name;
    this.folder = folder;
    this.size = size;
  }

  static DocumentNode of(ContentResolver resolver, Uri tree) {
    String id = DocumentsContract.getTreeDocumentId(tree);
    String name = ModStore.displayName(resolver, DocumentsContract.buildDocumentUriUsingTree(tree, id));
    return new DocumentNode(resolver, tree, id, name == null ? "" : name, true, 0);
  }

  @Override public String name() { return name; }
  @Override public boolean folder() { return folder; }
  @Override public long size() { return size; }

  @Override public List<InstallCopy.Node> children() throws IOException {
    if (kids != null) return kids;
    List<InstallCopy.Node> out = new ArrayList<>();
    try (Cursor c = resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), new String[] {
        Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE},
        null, null, null)) {
      if (c == null) throw new IOException("the folder " + name + " cannot be read");
      while (c.moveToNext()) {
        String n = c.getString(1);
        if (n == null) continue;
        out.add(new DocumentNode(resolver, tree, c.getString(0), n, Document.MIME_TYPE_DIR.equals(c.getString(2)),
            c.isNull(3) ? 0 : c.getLong(3)));
      }
    } catch (SecurityException | IllegalArgumentException e) {
      throw new IOException("the folder " + name + " cannot be read", e);
    }
    return kids = out;
  }

  @Override public InputStream open() throws IOException {
    InputStream in = resolver.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id));
    if (in == null) throw new IOException(name + " cannot be read");
    return in;
  }
}
