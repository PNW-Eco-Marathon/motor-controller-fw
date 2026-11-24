% live_current_plot.m - Live plot of the binary current stream from the Teensy
%
% The board samples at 80 kHz and sends the mean of every 20 samples (4 kHz, see
% CURRENT_MEAS_STREAM_AVERAGE); the rate is read from the stream header.
%
% Run this script (F5 or "Run").
%   - The plot starts at t = 0 and grows to the right: the whole recording stays visible.
%   - Light line: every streamed sample (min/max envelope). Dark line: moving mean over
%     SMOOTH_S, which removes most of the remaining ADC noise. Saved data stays unsmoothed,
%     apart from the extra current_smooth_A column.
%   - "Stop" ends the stream and redraws every sample, so you can zoom in as far as you like
%     (zoom/pan tools in the figure toolbar, data tips show exact values).
%   - "Save" writes everything recorded so far to captures/:
%       live_<date>.csv  every sample: time_s, raw_adc (0..4095), current_A, current_smooth_A
%       live_<date>.mat  same data for MATLAB (load), plus rate_hz
%       live_<date>.fig  the plot with every sample, zoomable without limit (openfig)
%       live_<date>.png  picture of the whole plot
%   - Closing the window also stops the stream.
% Close the serial monitor first: only one program can open the port.
%
% Memory: about 6 bytes per sample = ~1.5 MB per minute at 4 kHz; a saved .fig is larger
% (~32 bytes per sample with both lines).
%
% The script sends 's' to start the stream and 'x' to stop it.
% Packet format (little-endian, see src/main.c):
%   u16 magic 0xA55A | u16 count | u32 seq | u16 flags (bit0 = gap) | u16 sum | u16 samples[count]

% ---- update these for your device -----------------------------------------------------------
port     = "COM4";    % Device Manager -> Ports (COM & LPT) -> "USB Serial Device (COMx)"
baudRate = 115200;    % ignored by Teensy USB (always full USB speed), any value works

% ---- must match the firmware (current_measurement.c) ------------------------------------------
ADC_VREF_V  = 3.3;              % ADC full scale
ADC_MAX_RAW = 4095;             % 12-bit
MIDPOINT_V  = ADC_VREF_V / 2;   % sense amp output at 0 A
AMP_GAIN    = 50;               % current-sense amplifier gain, V/V
SHUNT_OHMS  = 0.0005;           % shunt resistance (0.5 mOhm)

% raw ADC counts -> amps through the shunt
raw2amps = @(raw) (double(raw) * ADC_VREF_V / ADC_MAX_RAW - MIDPOINT_V) / (AMP_GAIN * SHUNT_OHMS);

% ---- display ----------------------------------------------------------------------------------
Y_LIMITS_A      = [-2 2];   % fixed current axis, amps
PLOT_MAX_POINTS = 20000;    % live view draws a min/max envelope with at most this many points
REDRAW_S        = 0.1;      % live redraw period (10 frames per second)
STATS_WINDOW_S  = 0.1;      % title shows mean/std/min/max over the newest samples
SMOOTH_S        = 0.001;    % moving-mean window of the dark line, seconds (1 ms = 4 samples at 4 kHz)

% ---- open the port (closes a port left open by an earlier run, e.g. after Ctrl+C) --------------
if exist("sp", "var")
    stop_stream(sp);
    clear sp
end
sp = serialport(port, baudRate, "Timeout", 1);
flush(sp);
write(sp, "s", "char");

% ---- wait for the "SEMSTREAM,<rate>\r\n" header (status text may come first) -------------------
buf  = uint8([]);
rate = [];
t0   = tic;
while isempty(rate) && toc(t0) < 5
    buf = [buf, read_available(sp)]; %#ok<AGROW>
    txt = char(buf);
    if contains(txt, "SEMSTREAM_ERR")
        stop_stream(sp);
        error("The board reported that the stream failed to start.");
    end
    k = strfind(txt, 'SEMSTREAM,');
    if ~isempty(k)
        e = strfind(txt(k(1):end), sprintf('\r\n'));
        if ~isempty(e)
            lineEnd = k(1) + e(1) - 2;
            rate    = str2double(txt(k(1) + 10:lineEnd));
            buf     = buf(lineEnd + 3:end);
        end
    end
    if isempty(rate)
        pause(0.01);
    end
end
if isempty(rate) || isnan(rate)
    stop_stream(sp);
    error("No stream header received: flash the latest firmware and try again.");
end
fprintf("Streaming from %s at %d Hz. Press Stop (or close the window) to end.\n", port, rate);
smoothN = max(1, round(SMOOTH_S * rate));   % moving-mean length in samples

% ---- figure ------------------------------------------------------------------------------------
fig = figure("Name", "Live current", "NumberTitle", "off");
ax  = axes(fig);
h   = plot(ax, NaN, NaN, "-", "Color", [0.65 0.8 1.0]);                   % every sample
hold(ax, "on");
hs  = plot(ax, NaN, NaN, "-", "Color", [0 0.25 0.6], "LineWidth", 1.2);   % moving mean
hold(ax, "off");
legend(ax, ["samples", sprintf("mean over %.1f ms", smoothN * 1000 / rate)], "Location", "southwest");
grid(ax, "on");
xlabel(ax, "Time (s)");
ylabel(ax, "Current (A)");
ylim(ax, Y_LIMITS_A);
ttl = title(ax, "Waiting for data...");
setappdata(fig, "saveRequested", false);
setappdata(fig, "stopRequested", false);
uicontrol(fig, "Style", "pushbutton", "String", "Stop", "Units", "normalized", ...
          "Position", [0.76 0.94 0.1 0.05], ...
          "Callback", @(~, ~) setappdata(fig, "stopRequested", true));
uicontrol(fig, "Style", "pushbutton", "String", "Save", "Units", "normalized", ...
          "Position", [0.88 0.94 0.1 0.05], ...
          "Callback", @(~, ~) setappdata(fig, "saveRequested", true));

% ---- recording: every sample since the start (grows in chunks) ---------------------------------
capacity = round(60 * rate);              % first minute, doubled when full
recSeq   = zeros(capacity, 1, "uint32");  % sample number (time = seq / rate)
recRaw   = zeros(capacity, 1, "uint16");  % raw ADC counts
nRec     = 0;
expected = [];
nGaps    = 0;
nSyncErr = 0;
lastDraw = tic;

% ---- main loop ---------------------------------------------------------------------------------
while isvalid(fig) && ~getappdata(fig, "stopRequested")
    buf = [buf, read_available(sp)]; %#ok<AGROW>
    [seqs, gaps, samples, buf, errs] = parse_packets(buf);
    nSyncErr = nSyncErr + errs;

    for i = 1:numel(seqs)
        n = numel(samples{i});
        if gaps(i) || (~isempty(expected) && seqs(i) ~= expected)
            nGaps = nGaps + 1;
        end
        expected = seqs(i) + n;
        if nRec + n > capacity
            capacity = max(2 * capacity, nRec + n);
            recSeq(capacity, 1) = 0;   % grow
            recRaw(capacity, 1) = 0;
        end
        recSeq(nRec + 1:nRec + n) = uint32(seqs(i) + (0:n - 1)');
        recRaw(nRec + 1:nRec + n) = samples{i};
        nRec = nRec + n;
    end

    if getappdata(fig, "saveRequested")
        setappdata(fig, "saveRequested", false);
        save_recording(recSeq(1:nRec), recRaw(1:nRec), rate, raw2amps, Y_LIMITS_A, smoothN);
    end

    if toc(lastDraw) >= REDRAW_S && nRec > 0
        lastDraw = tic;
        % whole recording from t = 0, drawn as a min/max envelope so peaks are never hidden
        [xe, ye] = envelope(recSeq(1:nRec), recRaw(1:nRec), floor(PLOT_MAX_POINTS / 2));
        set(h, "XData", xe / rate, "YData", raw2amps(ye));
        [xs, ys] = smoothed(recSeq(1:nRec), recRaw(1:nRec), smoothN, PLOT_MAX_POINTS);
        set(hs, "XData", xs / rate, "YData", raw2amps(ys));
        tNow = double(recSeq(nRec)) / rate;
        xlim(ax, [0, max(tNow, 0.01)]);
        ylim(ax, Y_LIMITS_A);
        recent = raw2amps(recRaw(max(1, nRec - round(STATS_WINDOW_S * rate) + 1):nRec));
        ttl.String = sprintf("t = %.1f s   last %.0f ms: mean %.3f A  std %.3f  min %.3f  max %.3f   gaps %d  sync err %d", ...
                             tNow, STATS_WINDOW_S * 1000, mean(recent), std(recent), min(recent), max(recent), ...
                             nGaps, nSyncErr);
    end
    drawnow limitrate;   % keeps the window and buttons responsive
    if sp.NumBytesAvailable == 0
        pause(0.002);
    end
end

% ---- stopped: release the port --------------------------------------------------------------------
stop_stream(sp);
clear sp
recSeq = recSeq(1:nRec);
recRaw = recRaw(1:nRec);
fprintf("Stream stopped: %d samples (%.1f s), %d gaps.\n", nRec, nRec / rate, nGaps);

% Stop button (window still open): redraw every sample so zooming shows real data
if isvalid(fig) && nRec > 0
    [tFull, aFull] = full_resolution(recSeq, recRaw, rate, raw2amps);
    set(h, "XData", tFull, "YData", aFull);
    set(hs, "XData", tFull, "YData", smooth_full(aFull, smoothN));
    ttl.String = sprintf("Stopped: %d samples, %.1f s. Zoom in freely; Save writes .fig + .mat", ...
                         nRec, nRec / rate);
    set(findobj(fig, "String", "Stop"), "Enable", "off");
    set(findobj(fig, "String", "Save"), "Callback", ...
        @(~, ~) save_recording(recSeq, recRaw, rate, raw2amps, Y_LIMITS_A, smoothN));
end

% ================================================================================================
% Local functions (must stay at the end of the script)
% ================================================================================================
function data = read_available(sp)
    n = sp.NumBytesAvailable;
    if n > 0
        data = uint8(read(sp, n, "uint8"));
        data = data(:).';
    else
        data = uint8([]);
    end
end

function [seqs, gaps, samples, rest, nErr] = parse_packets(buf)
% Pull complete packets out of buf; incomplete ones stay in rest for the next call.
    seqs    = zeros(0, 1);
    gaps    = false(0, 1);
    samples = {};
    nErr    = 0;
    pos     = 1;
    L       = numel(buf);
    while true
        rel = [];
        if pos < L
            rel = find(buf(pos:L - 1) == 90 & buf(pos + 1:L) == 165, 1);   % 0x5A 0xA5
        end
        if isempty(rel)
            if pos <= L && buf(L) == 90
                rest = buf(L);      % may be the first half of the next magic
            else
                rest = uint8([]);
            end
            return;
        end
        k = pos + rel - 1;
        if L - k + 1 < 12
            rest = buf(k:L);
            return;
        end
        count = double(typecast(buf(k + 2:k + 3), "uint16"));
        if count < 1 || count > 256
            nErr = nErr + 1;
            pos  = k + 1;
            continue;
        end
        last = k + 11 + 2 * count;
        if last > L
            rest = buf(k:L);
            return;
        end
        s   = typecast(buf(k + 12:last), "uint16");
        chk = double(typecast(buf(k + 10:k + 11), "uint16"));
        if mod(sum(double(s)), 65536) ~= chk   % false magic inside data: resync
            nErr = nErr + 1;
            pos  = k + 1;
            continue;
        end
        flags               = typecast(buf(k + 8:k + 9), "uint16");
        seqs(end + 1, 1)    = double(typecast(buf(k + 4:k + 7), "uint32")); %#ok<AGROW>
        gaps(end + 1, 1)    = bitand(flags, 1) ~= 0;                         %#ok<AGROW>
        samples{end + 1, 1} = s(:);                                          %#ok<AGROW>
        pos = last + 1;
    end
end

function [xe, ye] = envelope(seq, raw, nBuckets)
% Min and max of each bucket, interleaved: a fast plot that still shows every peak.
    N = numel(raw);
    if N <= 2 * nBuckets
        xe = double(seq);
        ye = raw;
        return;
    end
    per = ceil(N / nBuckets);
    nb  = ceil(N / per);
    pad = per * nb - N;
    R   = reshape([raw; repmat(raw(end), pad, 1)], per, nb);
    T   = double(seq(1:per:end)).';
    xe  = reshape([T; T], [], 1);
    ye  = reshape([min(R, [], 1); max(R, [], 1)], [], 1);
end

function [xs, ys] = smoothed(seq, raw, n, maxPoints)
% Moving mean over n samples, thinned to at most maxPoints for the live view.
    ys  = movmean(double(raw), n);
    xs  = double(seq);
    per = max(1, ceil(numel(ys) / maxPoints));
    xs  = xs(1:per:end);
    ys  = ys(1:per:end);
end

function s = smooth_full(a, n)
% Moving mean of the full-resolution current; NaN gap markers stay NaN so the line still breaks.
    s = movmean(a, n, "omitnan");
    s(isnan(a)) = NaN;
end

function [t, a] = full_resolution(seq, raw, rate, raw2amps)
% Every sample in seconds/amps, with a NaN wherever samples were lost so the line breaks there.
    t = double(seq) / rate;
    a = raw2amps(raw);
    gapAt = find(diff(double(seq)) ~= 1);
    if ~isempty(gapAt)
        shift = zeros(numel(t), 1);
        shift(gapAt + 1) = 1;
        idx = (1:numel(t)).' + cumsum(shift);   % each gap pushes later samples one slot on
        tt = NaN(numel(t) + numel(gapAt), 1);
        aa = tt;
        tt(idx) = t;
        aa(idx) = a;
        t = tt;
        a = aa;
    end
end

function save_recording(seq, raw, rate, raw2amps, yLimits, smoothN)
    if isempty(raw)
        return;
    end
    outDir = fullfile(fileparts(mfilename("fullpath")), "..", "captures");
    if ~isfolder(outDir)
        mkdir(outDir);
    end
    base = fullfile(outDir, "live_" + string(datetime("now", "Format", "yyyyMMdd_HHmmss")));
    fprintf("Saving %d samples...\n", numel(raw));

    % data files: every sample with its raw ADC value (0..4095), time and current
    % current_smooth_A: moving mean over smoothN samples (does not average across gaps)
    [t, a] = full_resolution(seq, raw, rate, raw2amps);
    sAll   = smooth_full(a, smoothN);
    data = struct("time_s", double(seq) / rate, "raw", raw, "current_A", raw2amps(raw), ...
                  "current_smooth_A", sAll(~isnan(a)), "rate_hz", rate, "smooth_samples", smoothN);
    save(base + ".mat", "-struct", "data");                      % MATLAB: load(...)
    writetable(table(data.time_s, double(raw), data.current_A, data.current_smooth_A, ...
                     'VariableNames', {'time_s', 'raw_adc', 'current_A', 'current_smooth_A'}), ...
               base + ".csv");                                   % Excel/Python

    % figure files: every sample, so the .fig can be zoomed without limit after openfig()
    f  = figure("Visible", "off", "Name", "Current recording");
    fa = axes(f);
    plot(fa, t, a, "-", "Color", [0.65 0.8 1.0]);
    hold(fa, "on");
    plot(fa, t, sAll, "-", "Color", [0 0.25 0.6], "LineWidth", 1.2);
    hold(fa, "off");
    legend(fa, ["samples", sprintf("mean over %d samples", smoothN)], "Location", "southwest");
    grid(fa, "on");
    xlabel(fa, "Time (s)");
    ylabel(fa, "Current (A)");
    ylim(fa, yLimits);
    title(fa, sprintf("%d samples at %d Hz (%.1f s)", numel(raw), rate, numel(raw) / rate));
    savefig(f, base + ".fig");                                    % zoomable MATLAB figure
    exportgraphics(f, base + ".png", "Resolution", 200);          % picture of the whole plot
    close(f);
    fprintf("Saved %s.csv/.mat (raw ADC + current) and .fig/.png (plot)\n", base);
    fprintf("Open the zoomable plot with: openfig(""%s.fig"", ""visible"")\n", base);
end

function stop_stream(sp)
    try
        write(sp, "x", "char");   % back to text status on the board
    catch
    end
    try
        delete(sp);
    catch
    end
end
