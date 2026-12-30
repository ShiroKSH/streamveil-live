using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;

internal sealed class ChromeSetup : Form
{
    static string Hash(Stream stream)
    {
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "").ToLowerInvariant();
    }

    static void CheckPath(string path)
    {
        if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Выберите папку без символических ссылок.");
    }

    static void VerifyTree(string path, Dictionary<string, string> expected)
    {
        CheckPath(path);
        foreach (string child in Directory.EnumerateFileSystemEntries(path)) {
            CheckPath(child);
            if (Directory.Exists(child)) {
                VerifyTree(child, expected);
                continue;
            }
            string hash;
            if (!expected.TryGetValue(child, out hash))
                throw new IOException("В папке расширения есть посторонние файлы. Сохраните их и переименуйте папку.");
            using (var file = File.OpenRead(child))
                if (Hash(file) != hash) throw new IOException("Файлы отличаются. Переименуйте папку и повторите запуск.");
            expected.Remove(child);
        }
    }

    internal static string Prepare(string local)
    {
        if (String.IsNullOrEmpty(local) || !Path.IsPathRooted(local))
            throw new IOException("Нет доступа к локальной папке пользователя.");
        string root = Path.Combine(Path.GetFullPath(local), "StreamVeil Live");
        Directory.CreateDirectory(root);
        CheckPath(root);
        string dest = Path.Combine(root, "Chrome-" + Package.Version);
        string temp = Path.Combine(root, Guid.NewGuid().ToString("N"));
        bool existing = Directory.Exists(dest);
        var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("chrome.zip")) {
            if (stream == null || Hash(stream) != Package.Digest)
                throw new InvalidDataException("Проверка архива не пройдена. Скачайте помощник заново.");
            stream.Position = 0;
            using (var archive = new ZipArchive(stream, ZipArchiveMode.Read)) {
                if (archive.GetEntry("manifest.json") == null) throw new InvalidDataException();
                string folder = existing ? dest : temp;
                foreach (var item in archive.Entries) {
                    string name = item.FullName.Replace('/', Path.DirectorySeparatorChar);
                    string target = Path.GetFullPath(Path.Combine(folder, name));
                    if (Path.IsPathRooted(name) || name.Contains(":") ||
                        !target.StartsWith(folder + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException();
                    using (var src = item.Open()) {
                        if (existing) files.Add(target, Hash(src));
                        else {
                            Directory.CreateDirectory(Path.GetDirectoryName(target));
                            using (var output = new FileStream(target, FileMode.CreateNew, FileAccess.Write))
                                src.CopyTo(output);
                        }
                    }
                }
            }
        }
        if (existing) {
            VerifyTree(dest, files);
            if (files.Count != 0) throw new IOException("В папке не хватает файлов. Переименуйте её и повторите запуск.");
        } else Directory.Move(temp, dest);
        return dest;
    }

    static readonly Color Lime = Color.FromArgb(192, 249, 86);
    static readonly Color Muted = Color.FromArgb(174, 182, 188);
    void Line(string text, int y, int size, Color ink, bool heavy)
    {
        Controls.Add(new Label {
            Location = new Point(28, y), Size = new Size(548, size * 2 + 5),
            Font = new Font(heavy ? "Segoe UI Semibold" : "Segoe UI", size, FontStyle.Regular, GraphicsUnit.Pixel),
            Text = text, ForeColor = ink, UseMnemonic = false
        });
    }

    internal ChromeSetup(string folder)
    {
        Text = "StreamVeil Live";
        Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        StartPosition = FormStartPosition.CenterScreen;
        AutoScaleDimensions = new SizeF(96, 96);
        AutoScaleMode = AutoScaleMode.Dpi;
        ClientSize = new Size(604, 350);
        BackColor = Color.FromArgb(17, 20, 22);
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        Font = new Font("Segoe UI", 11);
        Line("StreamVeil Live   v" + Package.Version, 21, 15, Lime, true);
        Line("Добавить в Chrome", 51, 30, Color.WhiteSmoke, true);
        Line("1. Включите «Режим разработчика» в правом верхнем углу.", 113, 17, Color.WhiteSmoke, false);
        Line("2. Нажмите «Загрузить распакованное расширение».", 145, 17, Color.WhiteSmoke, false);
        Line("3. Вставьте путь в поле «Папка» и подтвердите выбор.", 177, 17, Color.WhiteSmoke, false);
        var box = new TextBox { ReadOnly = true, Text = folder, Location = new Point(32, 217),
            Width = 540, ForeColor = Color.WhiteSmoke, BackColor = Color.FromArgb(39, 43, 46),
            BorderStyle = BorderStyle.FixedSingle, Font = new Font("Segoe UI", 10) };
        Controls.Add(box);
        var launch = new Button { Text = "Скопировать путь и открыть Chrome", FlatStyle = FlatStyle.Flat,
            BackColor = Lime, ForeColor = BackColor, Location = new Point(32, 270), Size = new Size(344, 48),
            Font = new Font("Segoe UI Semibold", 11), Cursor = Cursors.Hand };
        launch.FlatAppearance.BorderSize = 0;
        launch.Click += delegate {
            try {
                Clipboard.SetText(folder);
                foreach (var place in new[] { Environment.SpecialFolder.ProgramFiles, Environment.SpecialFolder.ProgramFilesX86,
                                              Environment.SpecialFolder.LocalApplicationData }) {
                    string home = Environment.GetFolderPath(place);
                    if (String.IsNullOrEmpty(home)) continue;
                    string chrome = Path.Combine(home, @"Google\Chrome\Application\chrome.exe");
                    if (!File.Exists(chrome)) continue;
                    Process.Start(new ProcessStartInfo(chrome, "chrome://extensions/") { UseShellExecute = false });
                    launch.Text = "Скопировать и открыть ещё раз";
                    return;
                }
                MessageBox.Show(this, "Путь скопирован. Откройте chrome://extensions/ в Chrome.", Text);
            } catch (System.ComponentModel.Win32Exception) { Manual(box); }
              catch (System.Runtime.InteropServices.ExternalException) { Manual(box); }
        };
        Controls.Add(launch);
        AcceptButton = launch;
        ActiveControl = launch;
        var hint = new Label { Location = new Point(389, 270), Size = new Size(192, 50), TextAlign = ContentAlignment.MiddleCenter,
            Font = new Font("Segoe UI", 10), ForeColor = Muted, Text = "Оставьте папку на диске\nдля работы расширения" };
        Controls.Add(hint);
    }

    void Manual(TextBox box)
    {
        box.Focus();
        box.SelectAll();
        MessageBox.Show(this, "Скопируйте путь из окна и откройте chrome://extensions/ в Chrome.", Text);
    }

    [STAThread]
    static void Main()
    {
        Application.EnableVisualStyles();
        try {
            string folder = Prepare(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));
            Application.Run(new ChromeSetup(folder));
        } catch (Exception e) {
            MessageBox.Show(e.Message, "StreamVeil Live", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }
}
