% live_current_plot.m - Live plot of the 3-channel binary current stream from the Teensy
%
% The board samples A0, A2 and A3 (pins 14, 16, 17) at 40 kHz each, converted one after the
% other, and sends the mean of every 10 samples (4 kHz, see
% CURRENT_MEAS_STREAM_AVERAGE); the rate is read from the stream header.
%
% Run this script (F5 or "Run").
%   - Oscilloscope view: a fixed window of 10 time divisions, newest sample at the right edge (0).
%     Change the scale with the "Time/div" list or the mouse wheel, while running or stopped.
%     Everything is still recorded, whatever the window shows.
%   - Dim line: every streamed sample (min/max envelope). Bright line: moving mean over
%     SMOOTH_S, which removes most of the remaining ADC noise. Saved data stays unsmoothed,
%     apart from the extra smoothed-current columns.
%   - "Stop" ends the stream and shows absolute time over the whole recording: pan back through
%     it, rescale with Time/div, or zoom in as far as you like (zoom/pan tools in the figure toolbar, data tips show exact values).
%   - "Save" writes everything recorded so far to captures/:
%       live_<date>.csv  every sample: time_s, then raw, current and smoothed current per channel
%       live_<date>.mat  same data for MATLAB (load), one column per channel, plus rate_hz
%       live_<date>.fig  the plot with every sample, zoomable without limit (openfig)
%       live_<date>.png  picture of the whole plot
%   - Closing the window also stops the stream.
% Close the serial monitor first: only one program can open the port.
%
% Memory: about 10 bytes per frame = ~2.4 MB per minute at 4 kHz; a saved .fig is larger
% (~96 bytes per frame with all lines).
%
% The script sends 's' to start the stream and 'x' to stop it.
% Packet format (little-endian, see src/main.c):
%   u16 magic 0xA55A | u16 count | u32 seq | u16 flags (bit0 = gap) | u16 sum | u16 samples[count]
% samples are interleaved A0, A2, A3; count = frames x 3; seq counts frames.

% ---- update these for your device -----------------------------------------------------------
port     = "COM4";    % Device Manager -> Ports (COM & LPT) -> "USB Serial Device (COMx)"
baudRate = 115200;    % ignored by Teensy USB (always full USB speed), any value works

% ---- must match the firmware (current_measurement.c) ------------------------------------------
ADC_VREF_V  = 3.3;              % ADC full scale
ADC_MAX_RAW = 4095;             % 12-bit
MIDPOINT_V  = ADC_VREF_V / 2;   % sense amp output at 0 A
AMP_GAINS   = [50 20 100];      % current-sense amplifier gains, V/V: A0, A2, A3
SHUNT_OHMS  = 0.001;            % shunt resistance (1 mOhm)

% raw ADC counts (N x 3) -> amps through each shunt (N x 3)
raw2amps = @(raw) (double(raw) * ADC_VREF_V / ADC_MAX_RAW - MIDPOINT_V) ./ (AMP_GAINS * SHUNT_OHMS);

CH_NAMES    = ["Phase A (A0)", "Phase B (A2)", "Phase C (A3)"];   % legend
CH_KEYS     = ["A0", "A2", "A3"];                                  % column names in saved files
CH_COLORS   = [0.80 0.15 0.15; 0.10 0.55 0.20; 0.10 0.30 0.80];
SCOPE_COLORS = [1.00 0.85 0.10; 0.10 0.90 0.90; 1.00 0.35 0.85];   % live view (dark background)
nCh         = numel(AMP_GAINS);

% ---- display ----------------------------------------------------------------------------------
Y_LIMITS_A      = [-2 2];   % fixed current axis, amps (8 divisions)
TIME_DIVS_S     = [1 2 5 10 20 50 100 200 500 1000 2000 5000] / 1000;   % Time/div choices, seconds
TIME_DIV_S      = 0.1;      % Time/div at start (must be one of the choices): 10 divisions = 1 s window
X_DIVS          = 10;       % divisions across the window
PLOT_MAX_POINTS = 20000;    % live view draws a min/max envelope with at most this many points
REDRAW_S        = 0.1;      % live redraw period (10 frames per second)
STATS_WINDOW_S  = 0.1;      % title shows mean/std/min/max over the newest samples
SMOOTH_S        = 0.001;    % moving-mean window of the bright line, seconds (1 ms = 4 samples at 4 kHz)

% ---- open the port (closes a port left open by an earlier run, e.g. after Ctrl+C) --------------
if exist("sp", "var")
    stop_stream(sp);
    clear sp
end
sp = serialport(port, baudRate, "Timeout", 1);
flush(sp);
write(sp, "s", "char");

% ---- wait for the "SEMSTREAM,<rate>,<channels>\r\n" header (status text may come first) -------------------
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
            fields  = str2double(split(string(txt(k(1) + 10:lineEnd)), ","));
            if numel(fields) ~= 2 || fields(2) ~= nCh
                stop_stream(sp);
                error("Unexpected stream format: flash the latest firmware (3 channels) and try again.");
            end
            rate    = fields(1);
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
fig.Color = [0.15 0.15 0.15];
ax  = axes(fig, "Position", [0.09 0.1 0.88 0.68]);   % room for the buttons and the title lines
[h, hs] = make_lines(ax, CH_NAMES, SCOPE_COLORS, 0);
style_scope(ax, Y_LIMITS_A);
ttl = title(ax, "Waiting for data...", "Color", "w", "FontSize", 9);
setappdata(fig, "timeDiv", TIME_DIV_S);
setappdata(fig, "stopped", false);
apply_time_div(ax, TIME_DIV_S, X_DIVS, false);
disableDefaultInteractivity(ax);   % while running the mouse wheel changes Time/div instead
uicontrol(fig, "Style", "text", "String", "Time/div", "Units", "normalized", ...
          "Position", [0.01 0.935 0.1 0.045], "BackgroundColor", fig.Color, "ForegroundColor", "w");
divList = uicontrol(fig, "Style", "popupmenu", "String", time_div_labels(TIME_DIVS_S), ...
          "Units", "normalized", "Position", [0.11 0.94 0.14 0.05], ...
          "Value", find(abs(TIME_DIVS_S - TIME_DIV_S) < 1e-9, 1), ...
          "Callback", @(src, ~) select_time_div(fig, ax, src, src.Value, TIME_DIVS_S, X_DIVS));
fig.WindowScrollWheelFcn = @(~, ev) select_time_div(fig, ax, divList, ...
          divList.Value + sign(ev.VerticalScrollCount), TIME_DIVS_S, X_DIVS);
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
recSeq   = zeros(capacity, 1, "uint32");    % frame number (time = seq / rate)
recRaw   = zeros(capacity, nCh, "uint16");  % raw ADC counts, one column per channel
nRec     = 0;
expected = [];
nGaps    = 0;
nSyncErr = 0;
lastDraw = tic;

% ---- main loop ---------------------------------------------------------------------------------
while isvalid(fig) && ~getappdata(fig, "stopRequested")
    buf = [buf, read_available(sp)]; %#ok<AGROW>
    [seqs, gaps, samples, buf, errs] = parse_packets(buf, nCh);
    nSyncErr = nSyncErr + errs;

    for i = 1:numel(seqs)
        frames = reshape(samples{i}, nCh, []).';   % one row per frame
        n = size(frames, 1);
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
        recRaw(nRec + 1:nRec + n, :) = frames;
        nRec = nRec + n;
    end

    if getappdata(fig, "saveRequested")
        setappdata(fig, "saveRequested", false);
        save_recording(recSeq(1:nRec), recRaw(1:nRec, :), rate, raw2amps, Y_LIMITS_A, smoothN, CH_NAMES, CH_KEYS, CH_COLORS);
    end

    if toc(lastDraw) >= REDRAW_S && nRec > 0
        lastDraw = tic;
        % only the newest window, as a min/max envelope so peaks are never hidden; time is relative
        % to the newest sample. smoothN extra samples give the moving mean a clean left edge.
        nView = ceil(getappdata(fig, "timeDiv") * X_DIVS * rate) + smoothN + 1;
        view  = max(1, nRec - nView + 1):nRec;
        newest = double(recSeq(nRec));
        [xe, ye] = envelope(recSeq(view), recRaw(view, :), floor(PLOT_MAX_POINTS / 2));
        [xs, ys] = smoothed(recSeq(view), recRaw(view, :), smoothN, PLOT_MAX_POINTS);
        set_lines(h, (xe - newest) / rate, raw2amps(ye));
        set_lines(hs, (xs - newest) / rate, raw2amps(ys));
        tNow = newest / rate;
        recent = raw2amps(recRaw(max(1, nRec - round(STATS_WINDOW_S * rate) + 1):nRec, :));
        lines  = strings(nCh + 1, 1);
        lines(1) = sprintf("t = %.1f s   gaps %d   sync err %d   (last %.0f ms:)", ...
                           tNow, nGaps, nSyncErr, STATS_WINDOW_S * 1000);
        for ch = 1:nCh
            lines(ch + 1) = sprintf("%s: mean %.3f A  std %.3f  min %.3f  max %.3f", CH_NAMES(ch), ...
                                    mean(recent(:, ch)), std(recent(:, ch)), min(recent(:, ch)), max(recent(:, ch)));
        end
        ttl.String = lines;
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
recRaw = recRaw(1:nRec, :);
fprintf("Stream stopped: %d samples per channel (%.1f s), %d gaps.\n", nRec, nRec / rate, nGaps);

% Stop button (window still open): redraw every sample so zooming shows real data
if isvalid(fig) && nRec > 0
    [tFull, aFull] = full_resolution(recSeq, recRaw, rate, raw2amps);
    set_lines(h, tFull, aFull);
    set_lines(hs, tFull, smooth_full(aFull, smoothN));
    setappdata(fig, "stopped", true);
    xlabel(ax, "Time since start (s)");
    tEnd = double(recSeq(end)) / rate;
    xlim(ax, tEnd + [-X_DIVS 0] * getappdata(fig, "timeDiv"));
    ax.XTickMode = "auto";
    ax.XTickLabelMode = "auto";
    enableDefaultInteractivity(ax);
    fig.WindowScrollWheelFcn = "";   % wheel zooms the plot again; Time/div list still works
    ttl.String = sprintf("Stopped: %d samples, %.1f s. Pan and zoom freely; Save writes .fig + .mat", ...
                         nRec, nRec / rate);
    set(findobj(fig, "String", "Stop"), "Enable", "off");
    set(findobj(fig, "String", "Save"), "Callback", ...
        @(~, ~) save_recording(recSeq, recRaw, rate, raw2amps, Y_LIMITS_A, smoothN, CH_NAMES, CH_KEYS, CH_COLORS));
end

% ================================================================================================
% Local functions (must stay at the end of the script)
% ================================================================================================
function style_scope(ax, yLimits)
    set(ax, "Color", "k", "XColor", "w", "YColor", "w", "GridColor", [0.6 0.6 0.6], "GridAlpha", 0.5, "Box", "on");
    grid(ax, "on");
    ylim(ax, yLimits);
    yticks(ax, linspace(yLimits(1), yLimits(2), 9));   % 8 divisions
    xlabel(ax, "Time before newest sample (s)");
    ylabel(ax, "Current (A)");
    set(ax.Legend, "Color", [0.1 0.1 0.1], "TextColor", "w", "EdgeColor", [0.5 0.5 0.5]);
end

function labels = time_div_labels(divs)
    labels = cell(1, numel(divs));
    for i = 1:numel(divs)
        if divs(i) < 1
            labels{i} = sprintf('%g ms', divs(i) * 1000);
        else
            labels{i} = sprintf('%g s', divs(i));
        end
    end
end

function select_time_div(fig, ax, list, index, divs, nDivs)
    index = min(max(index, 1), numel(divs));
    list.Value = index;
    setappdata(fig, "timeDiv", divs(index));
    apply_time_div(ax, divs(index), nDivs, getappdata(fig, "stopped"));
end

function apply_time_div(ax, timeDiv, nDivs, stopped)
    width = timeDiv * nDivs;
    if stopped   % absolute time: keep the centre of the view
        xlim(ax, mean(ax.XLim) + [-0.5 0.5] * width);
    else         % running: newest sample at the right edge
        xlim(ax, [-width 0]);
        xticks(ax, (-nDivs:0) * timeDiv);
    end
end

function [h, hs] = make_lines(ax, names, colors, background)
% Per channel: faded line for every sample, full line for the moving mean (only these in the legend).
% background: 0 = black, 1 = white (the faded lines are mixed towards it).
    h  = gobjects(1, numel(names));
    hs = gobjects(1, numel(names));
    hold(ax, "on");
    for ch = 1:numel(names)
        h(ch) = plot(ax, NaN, NaN, "-", "Color", 0.35 * colors(ch, :) + 0.65 * background);
    end
    for ch = 1:numel(names)
        hs(ch) = plot(ax, NaN, NaN, "-", "Color", colors(ch, :), "LineWidth", 1.2);
    end
    hold(ax, "off");
    legend(hs, names, "Location", "southwest");
end

function set_lines(h, x, y)
    for ch = 1:numel(h)
        set(h(ch), "XData", x, "YData", y(:, ch));
    end
end

function data = read_available(sp)
    n = sp.NumBytesAvailable;
    if n > 0
        data = uint8(read(sp, n, "uint8"));
        data = data(:).';
    else
        data = uint8([]);
    end
end

function [seqs, gaps, samples, rest, nErr] = parse_packets(buf, nCh)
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
        if count < 1 || count > 256 || mod(count, nCh) ~= 0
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
    N = size(raw, 1);
    if N <= 2 * nBuckets
        xe = double(seq);
        ye = raw;
        return;
    end
    per = ceil(N / nBuckets);
    nb  = ceil(N / per);
    pad = per * nb - N;
    T   = double(seq(1:per:end)).';
    xe  = reshape([T; T], [], 1);
    ye  = zeros(2 * nb, size(raw, 2), "like", raw);
    for ch = 1:size(raw, 2)
        R = reshape([raw(:, ch); repmat(raw(end, ch), pad, 1)], per, nb);
        ye(:, ch) = reshape([min(R, [], 1); max(R, [], 1)], [], 1);
    end
end

function [xs, ys] = smoothed(seq, raw, n, maxPoints)
% Moving mean over n samples, thinned to at most maxPoints for the live view.
    ys  = movmean(double(raw), n, 1);
    xs  = double(seq);
    per = max(1, ceil(size(ys, 1) / maxPoints));
    xs  = xs(1:per:end);
    ys  = ys(1:per:end, :);
end

function s = smooth_full(a, n)
% Moving mean of the full-resolution current; NaN gap markers stay NaN so the line still breaks.
    s = movmean(a, n, 1, "omitnan");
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
        aa = NaN(numel(tt), size(a, 2));
        tt(idx) = t;
        aa(idx, :) = a;
        t = tt;
        a = aa;
    end
end

function save_recording(seq, raw, rate, raw2amps, yLimits, smoothN, names, keys, colors)
    if isempty(raw)
        return;
    end
    outDir = fullfile(fileparts(mfilename("fullpath")), "..", "captures");
    if ~isfolder(outDir)
        mkdir(outDir);
    end
    base = fullfile(outDir, "live_" + string(datetime("now", "Format", "yyyyMMdd_HHmmss")));
    fprintf("Saving %d samples...\n", size(raw, 1));

    % data files: every sample with its raw ADC value (0..4095), time and current
    % current_smooth_A: moving mean over smoothN samples (does not average across gaps)
    [t, a] = full_resolution(seq, raw, rate, raw2amps);
    sAll   = smooth_full(a, smoothN);
    data = struct("time_s", double(seq) / rate, "raw", raw, "current_A", raw2amps(raw), ...
                  "current_smooth_A", sAll(~isnan(t), :), "rate_hz", rate, "smooth_samples", smoothN, ...
                  "channels", {cellstr(keys)});
    save(base + ".mat", "-struct", "data");                      % MATLAB: load(...)
    T = table(data.time_s, 'VariableNames', {'time_s'});
    for ch = 1:numel(keys)
        T.("raw_" + keys(ch))                 = double(raw(:, ch));
        T.("current_" + keys(ch) + "_A")        = data.current_A(:, ch);
        T.("current_smooth_" + keys(ch) + "_A") = data.current_smooth_A(:, ch);
    end
    writetable(T, base + ".csv");                                % Excel/Python

    % figure files: every sample, so the .fig can be zoomed without limit after openfig()
    f  = figure("Visible", "off", "Name", "Current recording");
    fa = axes(f);
    [h, hs] = make_lines(fa, names, colors, 1);
    set_lines(h, t, a);
    set_lines(hs, t, sAll);
    grid(fa, "on");
    xlabel(fa, "Time (s)");
    ylabel(fa, "Current (A)");
    ylim(fa, yLimits);
    title(fa, sprintf("%d samples per channel at %d Hz (%.1f s)", size(raw, 1), rate, size(raw, 1) / rate));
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
