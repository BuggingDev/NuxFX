// SPDX-License-Identifier: GPL-3.0-or-later
// Dockable ScriptUI panel. Job files contain data, never ExtendScript.
(function (host) {
    var root = "C:/NuxLink/", key = /^NL\d{13}-\d+$/;
    var docked = typeof Panel !== "undefined" && host instanceof Panel;
    var panel = docked ? host : new Window("palette", "NuxLink", undefined, {resizeable:true});
    panel.orientation = "column";
    panel.alignChildren = ["fill", "top"];
    var list = panel.add("dropdownlist", undefined, []);
    var refresh = panel.add("button", undefined, "Refresh Premiere clips");
    var build = panel.add("button", undefined, "Open as composition");
    var format = panel.add("dropdownlist", undefined, ["Lossless AVI", "H.264 MP4"]);
    format.selection = 0;
    var send = panel.add("button", undefined, "Render back to Premiere");
    var status = panel.add("statictext", undefined, "", {multiline:true});
    status.preferredSize = [270, 62];

    function guarded(fn) {
        return function () {
            try { fn(); }
            catch (e) { status.text = "Error: " + e.message; }
        };
    }
    function request(id, headerOnly) {
        if (!key.test(id)) throw Error("Invalid job ID.");
        var file = new File(root + id + "/request.tsv");
        file.encoding = "UTF-8";
        if (!file.exists || file.length > 4194304 || !file.open("r")) throw Error("Cannot read " + id);
        var rows;
        try { rows = (headerOnly ? file.readln() : file.read()).replace(/^\uFEFF/, "").replace(/\r/g, "").split("\n"); }
        finally { file.close(); }
        var h = rows.shift().split("\t");
        var job = {id:id, name:decodeURIComponent(h[2]), width:+h[3], height:+h[4],
                   fps:+h[5], start:+h[6], end:+h[7], clips:[]};
        if (h[0] !== "NUX1" || h.length !== 8 || (!headerOnly && !rows.length) ||
            !(job.start >= 0 && job.end > job.start && job.end - job.start <= 10800 &&
              job.width >= 4 && job.width <= 30000 && job.height >= 4 && job.height <= 30000 &&
              job.fps >= 1 && job.fps <= 99)) throw Error("Unsupported composition settings.");
        for (var i = 0; i < rows.length; i++) {
            var p = rows[i].split("\t"), path = decodeURIComponent(p[0]);
            if (p.length !== 5 || !/^Z:\/.+\.(mp4|m4v|mov|avi|mxf|mts|m2ts|webm|mkv|mpg|mpeg|influx|r3d|braw|m2v|png|jpe?g|tiff?|exr|psd)$/i.test(path)
                || /[\x00-\x1f]/.test(path) || !(+p[1] >= job.start && +p[2] > +p[1] &&
                    +p[2] <= job.end && +p[3] >= 0 && isFinite(+p[3])))
                throw Error("Unsupported source or timing at clip " + (i + 1));
            job.clips.push({path:path, start:+p[1]-job.start, end:+p[2]-job.start,
                            trim:+p[3], name:decodeURIComponent(p[4])});
        }
        return job;
    }

    var titles = {};
    function reload() {
        list.removeAll();
        var folders = new Folder(root).getFiles("NL*"), ids = [], invalid = 0;
        for (var i = 0; i < folders.length; i++) if (key.test(folders[i].name)) ids.push(folders[i].name);
        ids.sort().reverse();
        for (i = 0; i < ids.length; i++) {
            try {
                // Immutable requests. Decode the layers only for the selected composition.
                if (!titles[ids[i]]) titles[ids[i]] = request(ids[i], true).name;
                var label = list.add("item", titles[ids[i]] + " \u00b7 " + ids[i]);
                label.job = ids[i];
            } catch (e) { invalid++; status.text = e.message; }
        }
        if (list.items.length) list.selection = 0;
        if (!invalid) status.text = ids.length ? "Choose a Premiere selection." : "Send clips from the Premiere panel.";
    }

    function compose() {
        if (!list.selection) throw Error("Refresh and choose a selection first.");
        var id = list.selection.job, tag = "NuxLink:" + id;
        for (var total = app.project.numItems, i = 1; i <= total; i++) {
            var existing = app.project.item(i);
            if (existing instanceof CompItem && existing.comment === tag) {
                if (existing.openInViewer) {
                    existing.openInViewer();
                    status.text = "Reopened " + existing.name;
                } else status.text = "Open " + existing.name + " in the Project panel.";
                return;
            }
        }
        // Many cuts can reference one file on a slow mounted drive.
        var job = request(id), files = {};
        for (i = 0; i < job.clips.length; i++) {
            var c = job.clips[i];
            if (files[c.path]) continue;
            files[c.path] = new File(c.path.replace(/%/g, "%25"));
            if (!files[c.path].exists) throw Error("Offline: " + c.path);
        }
        app.beginUndoGroup("NuxLink \u00b7 Import Premiere clips");
        try {
            var sources = {}, folder = app.project.items.addFolder("NuxLink " + job.id);
            var comp = app.project.items.addComp(job.name.substring(0, 80), job.width, job.height, 1,
                                                 job.end - job.start, job.fps);
            comp.parentFolder = folder;
            for (i = 0; i < job.clips.length; i++) {
                c = job.clips[i];
                if (!sources[c.path]) {
                    var opts = new ImportOptions(files[c.path]);
                    opts.sequence = false;
                    if (opts.canImportAs && typeof ImportAsType !== "undefined" && opts.canImportAs(ImportAsType.FOOTAGE))
                        opts.importAs = ImportAsType.FOOTAGE;
                    sources[c.path] = app.project.importFile(opts);
                    sources[c.path].parentFolder = folder;
                }
                var layer = comp.layers.add(sources[c.path]);
                layer.name = c.name;
                layer.startTime = c.start - c.trim;
                layer.inPoint = c.start;
                layer.outPoint = c.end;
                if (layer.hasAudio) layer.audioEnabled = false;
            }
            comp.comment = tag;
            if (comp.openInViewer) comp.openInViewer();
            status.text = "Linked " + job.clips.length + " layer(s). " +
                (comp.openInViewer ? "Original audio stays in Premiere." : "Open the comp in the Project panel.");
        } finally { app.endUndoGroup(); }
    }

    function publish() {
        var comp = app.project.activeItem;
        if (!(comp instanceof CompItem) || !/^NuxLink:NL\d{13}-\d+$/.test(comp.comment))
            throw Error("Select a linked composition.");
        var id = comp.comment.substring(8), job = request(id);
        if (comp.width !== job.width || comp.height !== job.height ||
            Math.abs(comp.frameRate - job.fps) > 0.001 ||
            Math.abs(comp.duration - (job.end - job.start)) > 0.5 / job.fps)
            throw Error("Restore the original comp size, duration and frame rate before publishing.");
        var queue = app.project.renderQueue;
        if (queue.rendering || $.global.nuxLinkPending) throw Error("Render already in progress.");
        for (var i = 1; i <= queue.numItems; i++)
            if (queue.item(i).status === RQItemStatus.QUEUED) throw Error("Uncheck other queued jobs first.");
        var mp4 = format.selection.index === 1;
        var path = root + id + "/v" + new Date().getTime() + (mp4 ? ".mp4" : ".avi");
        var temp = new File(path + ".tmp");
        if (new File(path).exists || !temp.open("w"))
            throw Error("Enable Allow Scripts to Write Files and Access Network in Scripting & Expressions.");
        temp.close();
        var item = queue.items.add(comp);
        try {
            var om = item.outputModule(1), templates = om.templates, chosen = "";
            for (i = 0; i < templates.length; i++) {
                if ((!mp4 && templates[i] === "Lossless") ||
                    (mp4 && /^H\.?264/i.test(templates[i]) && !/_HIDDEN/.test(templates[i]))) {
                    chosen = templates[i];
                    break;
                }
            }
            if (!chosen) throw Error("Output template unavailable. Try the other format.");
            om.applyTemplate(chosen);
            item.outputModule(1).file = new File(path);
            item.timeSpanStart = 0;
            item.timeSpanDuration = comp.duration;
            status.text = "Rendering " + job.name;
            queue.render();
        } catch (error) {
            temp.remove();
            if (!queue.rendering) item.remove();
            throw error;
        }
        $.global.nuxLinkPending = true;
        $.global.nuxLinkCheck = function () {
            try {
                var state = item.status;
                if (state === RQItemStatus.QUEUED || state === RQItemStatus.RENDERING ||
                    state === RQItemStatus.WILL_CONTINUE) {
                    app.scheduleTask("$.global.nuxLinkCheck()", 1000, false);
                    return;
                }
                var movie = new File(path);
                if (state !== RQItemStatus.DONE || !movie.exists || !movie.length)
                    throw Error("Render incomplete. Premiere keeps the previous version.");
                temp.encoding = "UTF-8";
                if (!temp.open("w")) throw Error("Cannot publish the result.");
                var ok = temp.write(String(movie.length));
                if (!temp.close() || !ok || !temp.rename(movie.name + ".done")) throw Error("Publish failed.");
                // The completion marker remains authoritative. This tiny hint lets the
                // CEP panel detect changes without crossing into Premiere's UI thread.
                var hint = new File(root + "latest.txt"), notified = false;
                try {
                    hint.encoding = "UTF-8";
                    if (hint.open("w")) {
                        notified = hint.write(id + "/" + movie.name);
                        notified = hint.close() && notified;
                    }
                } catch (ignored) { notified = false; }
                status.text = notified ? "Ready in Premiere \u00b7 " + movie.name :
                    "Ready. Click Import finished renders in Premiere.";
            } catch (e) {
                if (/\.tmp$/.test(temp.name)) temp.remove();
                status.text = "Error: " + e.message;
            }
            $.global.nuxLinkPending = false;
            $.global.nuxLinkCheck = null;
        };
        $.global.nuxLinkCheck();
    }
    refresh.onClick = guarded(reload);
    build.onClick = guarded(compose);
    send.onClick = guarded(publish);
    panel.onResizing = panel.onResize = function () { this.layout.resize(); };
    refresh.onClick();
    panel.layout.layout(true);
    if (panel instanceof Window) panel.show();
}(this));
