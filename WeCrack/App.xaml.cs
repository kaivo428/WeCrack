using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Threading;

namespace WeCrack;

// Custom process entry point. Owns startup so that ANY managed exception thrown while the app is
// coming up — App resource (XAML) load, MainWindow construction, or anything on the dispatcher — is
// written to a crash log and shown to the user, instead of the process dying as a bare Windows
// "Unknown Hard Error" box with nothing actionable in it.
//
// Note on scope: a true host-level failure (the single-file bundle failing to load/extract before
// managed code runs) happens BEFORE this method and cannot be caught here — that class of failure is
// addressed in WeCrack.csproj by not force-extracting the whole app to %TEMP% on launch. This entry
// point covers everything from the first managed instruction onward.
public static class EntryPoint
{
    [STAThread]
    public static int Main()
    {
        // Register the non-UI safety nets first, before anything can throw.
        AppDomain.CurrentDomain.UnhandledException += (_, e) =>
        {
            if (e.ExceptionObject is Exception ex) CrashLog.Write(ex, "AppDomain(terminating)");
        };
        TaskScheduler.UnobservedTaskException += (_, e) =>
        {
            CrashLog.Write(e.Exception, "UnobservedTask");
            e.SetObserved(); // don't let a stray background fault tear the process down
        };

        try
        {
            var app = new App();
            app.InitializeComponent();          // loads App.xaml's resource dictionary
            return app.Run(new MainWindow());   // blocks until the window closes
        }
        catch (Exception ex)
        {
            // Startup blew up before (or instead of) the dispatcher loop. Log it and tell the user
            // where the details went, rather than letting it escalate to a hard error.
            CrashLog.Write(ex, "Startup");
            CrashLog.ShowDialog(ex);
            return 1;
        }
    }
}

public partial class App : Application
{
    public App()
    {
        // UI-thread exceptions. Handled here (not in Main) because it needs the Application instance.
        DispatcherUnhandledException += (_, e) =>
        {
            CrashLog.Write(e.Exception, "Dispatcher");
            CrashLog.ShowDialog(e.Exception);
            e.Handled = true;
            Shutdown(1);
        };
    }
}

// Shared crash sink. Writes a self-contained, support-friendly report to %TEMP%\WeCrack-crash.log
// (environment + full exception) and can surface a MessageBox. Every method is best-effort and
// swallows its own failures — a logger that throws during a crash is worse than useless.
internal static class CrashLog
{
    private static string LogPath => Path.Combine(Path.GetTempPath(), "WeCrack-crash.log");

    public static void Write(Exception ex, string source)
    {
        try
        {
            var sb = new StringBuilder();
            sb.AppendLine($"=== {DateTime.Now:yyyy-MM-dd HH:mm:ss} [{source}] ===");
            sb.AppendLine($"WeCrack   : {AppVersion()}");
            sb.AppendLine($"OS        : {RuntimeInformation.OSDescription} ({RuntimeInformation.OSArchitecture})");
            sb.AppendLine($".NET      : {RuntimeInformation.FrameworkDescription}");
            sb.AppendLine($"Culture   : {System.Globalization.CultureInfo.CurrentCulture.Name}");
            sb.AppendLine(ex.ToString());
            sb.AppendLine();
            File.AppendAllText(LogPath, sb.ToString());
        }
        catch { /* nothing meaningful we can do while crashing */ }
    }

    public static void ShowDialog(Exception ex)
    {
        try
        {
            MessageBox.Show(
                $"{ex.GetType().Name}: {ex.Message}\n\n" +
                $"A full report was written to:\n{LogPath}",
                "WeCrack crashed",
                MessageBoxButton.OK, MessageBoxImage.Error);
        }
        catch { /* no UI available (e.g. very early failure) — the log still has it */ }
    }

    private static string AppVersion()
    {
        try { return Assembly.GetExecutingAssembly().GetName().Version?.ToString() ?? "unknown"; }
        catch { return "unknown"; }
    }
}
