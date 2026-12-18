using Pengu.Logging;

namespace Pengu.Migration;

/// <summary>
/// One-shot migrator that moves user state from the legacy install-dir layout
/// (where <c>config</c>, <c>datastore</c>, and <c>plugins/</c> sat next to
/// <c>Pengu.exe</c>) into the new <c>%LOCALAPPDATA%\.pengu\</c> root.
///
/// <para>Runs every launch but only acts when both conditions hold:</para>
/// <list type="bullet">
///   <item><description>The legacy item exists in <paramref name="installDir"/>.</description></item>
///   <item><description>The corresponding item under <paramref name="dataRoot"/> doesn't exist yet.</description></item>
/// </list>
///
/// <para>So a freshly migrated install no-ops on subsequent launches, and a
/// user who deliberately keeps a per-install config (e.g. a portable copy on
/// a USB drive — though we don't officially support that) won't get clobbered
/// once they have a data-root entry too.</para>
///
/// <para>Cross-volume safety: <see cref="Directory.Move"/> fails when source
/// and destination span different drives (common: install on D:\Games,
/// AppData on C:). We catch <see cref="IOException"/> from the move and fall
/// back to a recursive copy + delete.</para>
/// </summary>
public static class InstallMigrator
{
    public static void Run(string installDir, string dataRoot)
    {
        Directory.CreateDirectory(dataRoot);

        TryMoveFile(Path.Combine(installDir, "config"),    Path.Combine(dataRoot, "config"));
        TryMoveFile(Path.Combine(installDir, "datastore"), Path.Combine(dataRoot, "datastore"));
        TryMoveDir (Path.Combine(installDir, "plugins"),   Path.Combine(dataRoot, "plugins"));
    }

    private static void TryMoveFile(string src, string dst)
    {
        if (!File.Exists(src)) return;
        if (File.Exists(dst)) return;

        try
        {
            var dstDir = Path.GetDirectoryName(dst);
            if (!string.IsNullOrEmpty(dstDir))
                Directory.CreateDirectory(dstDir);
            File.Move(src, dst);
            Log.Info("Migrated {0} -> {1}", src, dst);
            return;
        }
        catch (IOException)
        {
            // Cross-volume, or the source is in use: copy, then delete.
        }
        catch (Exception ex)
        {
            Log.Error(ex, "Failed to migrate {0}", src);
            return;
        }

        try
        {
            File.Copy(src, dst, overwrite: false);
        }
        catch (Exception ex)
        {
            Log.Error(ex, "Failed to migrate {0} (copy fallback)", src);
            TryDelete(dst);
            return;
        }

        // The copy is the migration. A source that will not delete is left
        // behind, not a reason to throw the copy away.
        Log.Info("Migrated {0} -> {1} (copy)", src, dst);
        TryDelete(src);
    }

    private static void TryMoveDir(string src, string dst)
    {
        if (!Directory.Exists(src)) return;
        if (Directory.Exists(dst)) return;

        try
        {
            Directory.Move(src, dst);
            Log.Info("Migrated {0}\\ -> {1}\\", src, dst);
            return;
        }
        catch (IOException)
        {
            // Cross-volume, or something in the tree is in use: copy, then delete.
        }
        catch (Exception ex)
        {
            Log.Error(ex, "Failed to migrate {0}\\", src);
            return;
        }

        CopyThenDelete(src, dst);
    }

    /// <summary>
    /// The fallback for a directory that cannot be moved. Two separate steps
    /// with two separate failure rules:
    ///
    /// <para>If the <b>copy</b> fails, the source is still whole, so the
    /// partial destination is removed and the next launch retries.</para>
    ///
    /// <para>Once the copy is complete, the destination is the migrated data
    /// and is never removed. Deleting the source is clean-up: a failure there
    /// leaves files behind in the old place and nothing else. It used to roll
    /// the destination back, after the delete had already taken most of the
    /// source with it — and it fails on any read-only file, which every
    /// git-cloned plugin has under <c>.git</c>.</para>
    /// </summary>
    internal static bool CopyThenDelete(string src, string dst)
    {
        try
        {
            CopyDirectory(src, dst);
        }
        catch (Exception ex)
        {
            Log.Error(ex, "Failed to migrate {0}\\ (copy fallback)", src);
            DeleteDirectory(dst);
            return false;
        }

        Log.Info("Migrated {0}\\ -> {1}\\ (copy)", src, dst);
        if (!DeleteDirectory(src))
            Log.Warn("Migrated {0}\\, but the old folder could not be fully removed", src);
        return true;
    }

    private static void CopyDirectory(string src, string dst)
    {
        Directory.CreateDirectory(dst);
        foreach (var file in Directory.EnumerateFiles(src))
        {
            var leaf = Path.GetFileName(file);
            File.Copy(file, Path.Combine(dst, leaf), overwrite: false);
        }
        foreach (var sub in Directory.EnumerateDirectories(src))
        {
            var leaf = Path.GetFileName(sub);
            CopyDirectory(sub, Path.Combine(dst, leaf));
        }
    }

    /// <summary>Delete a tree, read-only files included (Directory.Delete
    /// stops at those). Best effort: false if anything is left.</summary>
    private static bool DeleteDirectory(string path)
    {
        try
        {
            if (!Directory.Exists(path)) return true;

            foreach (var file in Directory.EnumerateFiles(path, "*", SearchOption.AllDirectories))
            {
                try
                {
                    var attributes = File.GetAttributes(file);
                    if ((attributes & FileAttributes.ReadOnly) != 0)
                        File.SetAttributes(file, attributes & ~FileAttributes.ReadOnly);
                }
                catch { /* the delete below reports it */ }
            }

            Directory.Delete(path, recursive: true);
            return true;
        }
        catch (Exception ex)
        {
            Log.Warn("Could not remove {0}: {1}", path, ex.Message);
            return false;
        }
    }

    private static void TryDelete(string path)
    {
        try { if (File.Exists(path)) File.Delete(path); } catch { /* best effort */ }
    }
}
