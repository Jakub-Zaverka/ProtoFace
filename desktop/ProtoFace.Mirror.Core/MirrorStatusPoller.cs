using System.Diagnostics;

namespace ProtoFace.Mirror.Core;

// Status is diagnostic traffic. A slow HTTP request must never pause UDP frames.
public sealed class MirrorStatusPoller : IAsyncDisposable
{
    private readonly Func<CancellationToken, Task<MirrorStatus>> fetch;
    private readonly CancellationTokenSource cancellation;
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private Task<MirrorStatus>? pending;
    private TimeSpan next;
    public string? Error { get; private set; }

    public MirrorStatusPoller(Func<CancellationToken, Task<MirrorStatus>> fetch, CancellationToken token)
    {
        this.fetch = fetch;
        cancellation = CancellationTokenSource.CreateLinkedTokenSource(token);
    }

    public MirrorStatus? Poll()
    {
        MirrorStatus? status = null;
        if (pending is { IsCompleted: true })
        {
            try { status = pending.GetAwaiter().GetResult(); Error = null; }
            catch (HttpRequestException ex) { Error = ex.Message; }
            catch (OperationCanceledException ex) when (!cancellation.IsCancellationRequested) { Error = ex.Message; }
            finally { pending = null; next = clock.Elapsed + TimeSpan.FromMilliseconds(500); }
        }
        if (pending is null && clock.Elapsed >= next)
            pending = fetch(cancellation.Token);
        return status;
    }

    public async ValueTask DisposeAsync()
    {
        cancellation.Cancel();
        try { if (pending is not null) await pending.ConfigureAwait(false); }
        catch (Exception) { /* Observe the outstanding request during shutdown. */ }
        finally { cancellation.Dispose(); }
    }
}
