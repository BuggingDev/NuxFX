// SPDX-License-Identifier: GPL-3.0-or-later
// Dockable ScriptUI panel. Job files contain data, never ExtendScript.
// The same file is in the Startup folder. There it only listens for Premiere, so live links work without the panel.
(function (host) {
    var root = "C:/NuxLink/", key = /^NL\d{13}-\d+$/;
    var media = /^Z:\/.+\.(mp4|m4v|mov|avi|mxf|mts|m2ts|webm|mkv|mpg|mpeg|influx|r3d|braw|m2v|png|jpe?g|tiff?|exr|psd)$/i;
    // Premiere's numbers for its blend modes, in the names of After Effects.
    var modes = ["COLOR", "COLOR_BURN", "COLOR_DODGE", "DARKEN", "DARKER_COLOR", "DIFFERENCE", "DISSOLVE", "EXCLUSION",
        "HARD_LIGHT", "HARD_MIX", "HUE", "LIGHTEN", "LIGHTER_COLOR", "LINEAR_BURN", "LINEAR_DODGE", "LINEAR_LIGHT",
        "LUMINOSITY", "MULTIPLY", "NORMAL", "OVERLAY", "PIN_LIGHT", "SATURATION", "SCREEN", "SOFT_LIGHT", "VIVID_LIGHT",
        "SUBTRACT", "DIVIDE"];
    var quiet = /\/Startup\/[^\/]*$/i.test(String($.fileName).replace(/\\/g, "/"));
    // Premiere runs a second, hidden After Effects for its linked clips. Only the one that NuxFX started takes jobs.
    if (quiet && $.getenv("NUXFX_EDITOR") !== "1") return;
    if (quiet) $.setenv("NUXFX_EDITOR", "");
    var status = {};
    if (quiet) { listen(); return; }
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
    status = panel.add("statictext", undefined, "", {multiline:true});
    status.preferredSize = [270, 62];

    // Tasks outlive a closed panel. An error that leaves a task ends all scripting in After Effects until it restarts.
    function say(message) {
        try { status.text = message; } catch (closed) { /* The panel shows the next message after it opens again. */ }
    }
    function guarded(fn) {
        return function () {
            try { fn(); }
            catch (e) { say("Error: " + e.message); }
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
            if (p.length !== 5 || !media.test(path)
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
            } catch (e) { invalid++; say(e.message); }
        }
        if (list.items.length) list.selection = 0;
        if (!invalid) say(ids.length ? "Choose a Premiere selection." : "Send clips from the Premiere panel.");
    }

    function write(path, text) {
        var temp = new File(path + ".tmp"), old = new File(path);
        temp.encoding = "UTF-8";
        if (!temp.open("w"))
            throw Error("Enable Allow Scripts to Write Files and Access Network in Scripting & Expressions.");
        var ok = temp.write(text);
        ok = temp.close() && ok;
        if (ok && old.exists) old.remove();
        if (!ok || !temp.rename(old.name)) throw Error("Cannot write " + path);
    }
    function text(path) {
        var file = new File(path);
        file.encoding = "UTF-8";
        if (!file.exists || !file.open("r")) return "";
        try { return file.read().replace(/^\uFEFF/, ""); } finally { file.close(); }
    }
    function numbers(list) {
        var out = [];
        for (var i = 0; i < list.length; i++) {
            out.push(Number(list[i]));
            if (!isFinite(out[i])) throw Error("Unsupported value in the scene.");
        }
        return out;
    }
    // Data only: compositions, layers, and for each layer its transitions and effects with their parameters.
    function parseScene(data) {
        var rows = data.replace(/\r/g, "").split("\n"), comps = [], comp, layer, effect, curve;
        if (rows[0] !== "NUX2") throw Error("Update NuxFX and PremiereNux together.");
        for (var i = 1; i < rows.length; i++) {
            var f = rows[i].split("\t"), n;
            if (f[0] === "S") {
                n = numbers(f.slice(3));
                if (!(n[0] >= 4 && n[0] <= 30000 && n[1] >= 4 && n[1] <= 30000 && n[2] >= 1 && n[2] <= 99 && n[3] > 0 && n[3] <= 10800))
                    throw Error("Unsupported composition settings.");
                comp = {id:f[1], name:decodeURIComponent(f[2]), width:n[0], height:n[1], fps:n[2], duration:n[3], layers:[]};
                comps.push(comp);
            } else if (f[0] === "L") {
                n = numbers(f.slice(2, 8));
                if (!(n[0] >= 0 && n[1] > n[0] && n[2] >= 0 && n[3] > n[2])) throw Error("Unsupported timing in " + comp.name);
                layer = {source:decodeURIComponent(f[1]), start:n[0], end:n[1], from:n[2], to:n[3], back:n[4], fit:n[5],
                         name:decodeURIComponent(f[8]), transitions:[], effects:[]};
                comp.layers.push(layer);
            } else if (f[0] === "T") {
                n = numbers(f.slice(3, 5));
                layer.transitions.push({side:f[1], pair:f[2] === "pair", start:n[0], end:n[1], match:decodeURIComponent(f[5]),
                                        name:decodeURIComponent(f[6])});
            } else if (f[0] === "F") {
                effect = {match:decodeURIComponent(f[1]), name:decodeURIComponent(f[2]), values:{}, order:[]};
                layer.effects.push(effect);
            } else if (f[0] === "V") {
                curve = {name:decodeURIComponent(f[2]), kind:f[3], value:numbers(f.slice(4)), keys:[]};
                effect.values[f[1]] = curve;
                effect.order.push(Number(f[1]));
            } else if (f[0] === "K") {
                n = numbers([f[1]].concat(f.slice(4)));
                curve.keys.push({time:n[0], hold:f[2] === "H", value:n.slice(1)});
            }
        }
        return comps;
    }
    function at(curve, time) {
        var k = curve.keys, i = 0, out = [];
        if (!k.length) return curve.value;
        if (time <= k[0].time) return k[0].value;
        while (i + 1 < k.length && k[i + 1].time <= time) i++;
        if (i + 1 === k.length || k[i].hold) return k[i].value;
        for (var j = 0; j < k[i].value.length; j++)
            out.push(k[i].value[j] + (k[i + 1].value[j] - k[i].value[j]) * (time - k[i].time) / (k[i + 1].time - k[i].time));
        return out;
    }
    // Sets one property from one or more curves. make() turns their values at one time into the value of After Effects.
    function animate(property, curves, make) {
        var times = [], holds = {}, i, j, values = [];
        for (i = 0; i < curves.length; i++)
            for (j = 0; j < curves[i].keys.length; j++) {
                times.push(curves[i].keys[j].time);
                if (curves[i].keys[j].hold) holds[curves[i].keys[j].time] = true;
            }
        function value(time) {
            var parts = [];
            for (var n = 0; n < curves.length; n++) parts.push(time === undefined ? curves[n].value : at(curves[n], time));
            return make.apply(null, parts);
        }
        if (!times.length) return property.setValue(value());
        times.sort(function (a, b) { return a - b; });
        for (i = times.length - 1; i > 0; i--) if (times[i] - times[i - 1] < 1e-5) times.splice(i, 1);
        for (i = 0; i < times.length; i++) values.push(value(times[i]));
        property.setValuesAtTimes(times, values);
        var spatial = property.propertyValueType === PropertyValueType.TwoD_SPATIAL ||
            property.propertyValueType === PropertyValueType.ThreeD_SPATIAL;
        for (i = 1; i <= property.numKeys && i <= times.length; i++) {
            property.setInterpolationTypeAtKey(i, KeyframeInterpolationType.LINEAR,
                holds[times[i - 1]] ? KeyframeInterpolationType.HOLD : KeyframeInterpolationType.LINEAR);
            if (spatial) {
                var flat = property.propertyValueType === PropertyValueType.TwoD_SPATIAL ? [0, 0] : [0, 0, 0];
                property.setSpatialTangentsAtKey(i, flat, flat);
            }
        }
    }
    function effectProperty(fx, index, name, last) {
        var same = function (n) { return n >= 1 && n <= fx.numProperties && fx.property(n).name === name; };
        if (same(index + 1)) return index + 1;
        for (var n = last + 1; n <= fx.numProperties; n++) if (same(n)) return n;
        return 0;
    }
    // Premiere counts the choices of a menu from 0, After Effects from 1. Only menus have a value text.
    function isMenu(property) {
        try { return typeof property.valueText === "string"; } catch (e) { return false; }
    }
    function crop(layer, sides) {
        var group = layer.property("ADBE Effect Parade");
        for (var i = 0; i < 4; i++) if (sides[i] && (sides[i].keys.length || Math.abs(sides[i].value[0]) > 0.001)) {
            group.addProperty("ADBE Linear Wipe");
            var wipe = group.property(group.numProperties);
            wipe.name = "Crop " + ["Left", "Top", "Right", "Bottom"][i];
            wipe.property(2).setValue([90, 180, 270, 0][i]);
            animate(wipe.property(1), [sides[i]], function (v) { return Math.max(0, Math.min(100, v[0])); });
        }
    }
    function addEffect(layer, effect, missing) {
        var match = effect.match.replace(/^AE\./, ""), group = layer.property("ADBE Effect Parade"), last = 0, e = effect.values;
        if (match === "ADBE AECrop" && !(e[4] && e[4].value[0]) && !(e[5] && (e[5].keys.length || e[5].value[0])))
            return crop(layer, [e[0], e[1], e[2], e[3]]);
        // Tint maps the same brightness to gray.
        if (match === "ADBE Black & White") { group.addProperty("ADBE Tint"); return; }
        var flip = /^ADBE (Horizontal|Vertical) Flip$/.exec(match);
        if (flip) {
            // After Effects has no flip effect. Its Transform effect with a negative scale draws the same.
            group.addProperty("ADBE Geometry2");
            flip = {fx:group.property(group.numProperties), axis:flip[1] === "Vertical" ? "ADBE Geometry2-0003" : "ADBE Geometry2-0004"};
            flip.fx.property("ADBE Geometry2-0011").setValue(0);
            flip.fx.property(flip.axis).setValue(-100);
            return;
        }
        if (!group || !group.canAddProperty(match)) { missing[effect.name] = true; return; }
        // Building an effect can make older references invalid. Ask for the last one again.
        group.addProperty(match);
        var fx = group.property(group.numProperties), width = layer.width, height = layer.height;
        // Premiere draws this effect the old way.
        if (match === "ADBE Brightness & Contrast 2") fx.property(3).setValue(1);
        for (var i = 0; i < effect.order.length; i++) {
            // Premiere's directional blur mixes light in another way. This length looks the most like it.
            var longer = match === "ADBE Motion Blur" && effect.order[i] === 1 ? 2.5 : 1;
            var curve = effect.values[effect.order[i]], n = /\S/.test(curve.name) ? effectProperty(fx, effect.order[i], curve.name, last) : 0;
            if (!n) continue;
            last = n;
            try {
                var property = fx.property(n), type = property.propertyValueType, menu = isMenu(property) ? 1 : 0;
                if (type === PropertyValueType.COLOR && curve.kind === "c")
                    animate(property, [curve], function (v) { return [v[0], v[1], v[2], 1]; });
                else if (type === PropertyValueType.TwoD_SPATIAL && curve.kind === "p")
                    animate(property, [curve], function (v) { return [v[0] * width, v[1] * height]; });
                else if (type === PropertyValueType.OneD && curve.value.length === 1)
                    animate(property, [curve], function (v) { return v[0] * longer + menu; });
            } catch (e) { /* A parameter that After Effects keeps read-only or in other limits stays at its default. */ }
        }
    }
    function dressLayer(layer, spec, comp, missing) {
        var transform = layer.property("ADBE Transform Group"), opacity = {value:[100], keys:[]}, i, e, fades = [];
        var width = layer.width, height = layer.height, fit = spec.fit ? Math.min(comp.width / width, comp.height / height) : 1;
        for (i = 0; i < spec.effects.length; i++) {
            e = spec.effects[i].values;
            if (spec.effects[i].match === "AE.ADBE Motion") {
                animate(transform.property("ADBE Anchor Point"), [e[5]], function (v) { return [v[0] * width, v[1] * height]; });
                animate(transform.property("ADBE Position"), [e[0]], function (v) { return [v[0] * comp.width, v[1] * comp.height]; });
                animate(transform.property("ADBE Scale"), e[3].value[0] ? [e[1], e[1]] : [e[2], e[1]],
                    function (x, y) { return [x[0] * fit, y[0] * fit]; });
                animate(transform.property("ADBE Rotate Z"), [e[4]], function (v) { return v[0]; });
                // Motion comes after every effect. A mask would come before them, so straight wipes do the crop.
                crop(layer, [e[7], e[8], e[9], e[10]]);
            } else if (spec.effects[i].match === "AE.ADBE Opacity") {
                opacity = e[0];
                var mode = modes[e[1] ? e[1].value[0] : 18];
                if (mode && mode !== "NORMAL" && BlendingMode[mode] !== undefined) layer.blendingMode = BlendingMode[mode];
            } else addEffect(layer, spec.effects[i], missing);
        }
        for (i = 0; i < spec.transitions.length; i++) {
            var t = spec.transitions[i], dip = /Dip To Black/i.test(t.match), into = t.side === "in", middle = (t.start + t.end) / 2;
            if (!dip && !/Dissolve/i.test(t.match)) { missing[t.name] = true; continue; }
            if (t.pair && !dip) {
                // The upper of the two layers fades in over the lower one, which stays until then.
                if (into) fades.push([t.start, t.end, 0]);
                continue;
            }
            fades.push(into ? [t.pair ? middle : t.start, t.end, 0] : [t.start, t.pair ? middle : t.end, 1]);
        }
        var parts = [opacity];
        for (i = 0; i < fades.length; i++)
            parts.push({value:[1], keys:[{time:fades[i][0], value:[fades[i][2]]}, {time:fades[i][1], value:[1 - fades[i][2]]}]});
        animate(transform.property("ADBE Opacity"), parts, function (v) {
            for (var n = 1, out = v[0]; n < arguments.length; n++) out *= arguments[n][0];
            return out;
        });
    }
    function timeLayer(layer, spec, comp, still) {
        var start = spec.start, end = spec.end, frame = 1 / comp.fps, speed = (spec.to - spec.from) / (end - start);
        for (var i = 0; i < spec.transitions.length; i++) {
            var t = spec.transitions[i];
            if (t.pair && /Dissolve/i.test(t.match)) {
                if (t.side === "in") start = Math.min(start, t.start);
                else end = Math.max(end, t.end);
            }
        }
        if (still) layer.startTime = start;
        else if (Math.abs(speed - 1) < 0.0005 && !spec.back) layer.startTime = spec.start - spec.from;
        else {
            layer.startTime = 0;
            layer.timeRemapEnabled = true;
            var remap = layer.property("ADBE Time Remapping"), last = end - frame, limit = layer.source.duration - layer.source.frameDuration;
            var source = function (time) {
                // The time of a reversed clip counts from the end of its media.
                var run = spec.from + (time - spec.start) * speed;
                var v = spec.back ? layer.source.duration - layer.source.frameDuration - run : run;
                return Math.max(0, Math.min(limit, v));
            };
            remap.setValuesAtTimes([start, last], [source(start), source(last)]);
            for (i = remap.numKeys; i > 0; i--)
                if (Math.abs(remap.keyTime(i) - start) > frame / 4 && Math.abs(remap.keyTime(i) - last) > frame / 4) remap.removeKey(i);
            for (i = 1; i <= remap.numKeys; i++)
                remap.setInterpolationTypeAtKey(i, KeyframeInterpolationType.LINEAR, KeyframeInterpolationType.LINEAR);
        }
        layer.inPoint = start;
        layer.outPoint = end;
        if (spec.back && !still) backwards(spec, layer.source.duration - layer.source.frameDuration, speed, frame);
        else retime(spec, function (time) { return spec.start + (time - spec.from) / speed; });
    }
    function retime(spec, clock) {
        for (var i = 0; i < spec.effects.length; i++) for (var n in spec.effects[i].values) {
            var keys = spec.effects[i].values[n].keys;
            for (var j = 0; j < keys.length; j++) keys[j].time = clock(keys[j].time);
        }
    }
    // A reversed clip meets its keys from the last one. A held value then follows the key after it.
    function backwards(spec, last, speed, frame) {
        retime(spec, function (time) { return spec.start + (last - spec.from - time) / speed; });
        for (var i = 0; i < spec.effects.length; i++) for (var n in spec.effects[i].values) {
            var curve = spec.effects[i].values[n], keys = [];
            for (var j = curve.keys.length - 1; j >= 0; j--) {
                var held = j > 0 && curve.keys[j - 1].hold;
                keys.push({time:curve.keys[j].time, hold:held, value:curve.keys[j].value});
                if (held) keys.push({time:curve.keys[j].time + frame / 8, hold:true, value:curve.keys[j - 1].value});
            }
            curve.keys = keys;
        }
    }
    function buildScene(id, data, missing) {
        var specs = parseScene(data), sources = {}, made = {}, comp, i, j, spec, path;
        for (i = 0; i < specs.length; i++) for (j = 0; j < specs[i].layers.length; j++) {
            path = specs[i].layers[j].source;
            if (/^[@!]/.test(path) || sources[path]) continue;
            if (!media.test(path) || /[\x00-\x1f]/.test(path)) throw Error("Unsupported source " + path);
            sources[path] = new File(path.replace(/%/g, "%25"));
            if (!sources[path].exists) throw Error("Offline: " + path);
        }
        app.beginUndoGroup("NuxLink \u00b7 Import Premiere clips");
        try {
            var folder = app.project.items.addFolder("NuxLink " + id), done = false;
            for (path in sources) {
                sources[path] = footage(sources[path]);
                sources[path].parentFolder = folder;
            }
            for (i = 0; i < specs.length; i++) {
                spec = specs[i];
                comp = app.project.items.addComp(spec.name.substring(0, 80), spec.width, spec.height, 1, spec.duration, spec.fps);
                comp.parentFolder = folder;
                for (j = 0; j < spec.layers.length; j++) {
                    var item = spec.layers[j], layer, still = false;
                    if (item.source === "!adjustment") {
                        layer = comp.layers.addSolid([1, 1, 1], item.name.substring(0, 80), spec.width, spec.height, 1, spec.duration);
                        layer.adjustmentLayer = still = true;
                    } else {
                        var from = item.source.charAt(0) === "@" ? made[item.source.substring(1)] : sources[item.source];
                        if (!from) throw Error("Incomplete scene.");
                        layer = comp.layers.add(from);
                        still = !!(from.mainSource && from.mainSource.isStill);
                    }
                    layer.name = item.name;
                    if (layer.hasAudio) layer.audioEnabled = false;
                    timeLayer(layer, item, spec, still);
                    dressLayer(layer, item, spec, missing);
                }
                made[spec.id] = comp;
            }
            comp = made["0"];
            comp.comment = "NuxLink:" + id;
            if (comp.openInViewer) comp.openInViewer();
            done = true;
        } finally {
            if (!done && folder) folder.remove();
            app.endUndoGroup();
        }
        return comp;
    }
    function footage(file) {
        var opts = new ImportOptions(file);
        opts.sequence = false;
        if (opts.canImportAs && typeof ImportAsType !== "undefined" && opts.canImportAs(ImportAsType.FOOTAGE))
            opts.importAs = ImportAsType.FOOTAGE;
        return app.project.importFile(opts);
    }

    function compose(id) {
        var tag = "NuxLink:" + id;
        for (var total = app.project.numItems, i = 1; i <= total; i++) {
            var existing = app.project.item(i);
            if (existing instanceof CompItem && existing.comment === tag) {
                if (existing.openInViewer) {
                    existing.openInViewer();
                    say("Reopened " + existing.name);
                } else say("Open " + existing.name + " in the Project panel.");
                return existing;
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
                    sources[c.path] = footage(files[c.path]);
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
            say("Linked " + job.clips.length + " layer(s). " +
                (comp.openInViewer ? "Original audio stays in Premiere." : "Open the comp in the Project panel."));
            return comp;
        } finally { app.endUndoGroup(); }
    }

    // Premiere asked for a live composition. It reads the saved project, so an untitled one goes next to the
    // Premiere project. An empty untitled project continues the one that is already there.
    function live(id) {
        if (!key.test(id) || new File(root + id + "/comp.tsv").exists) return;
        var base = decodeURIComponent(text(root + id + "/live.tsv")).replace(/\.prproj$/i, "") + " NuxLink";
        if (!/^Z:\/./.test(base) || /[\x00-\x1f]/.test(base)) throw Error("Invalid project path.");
        base = base.replace(/%/g, "%25");
        var target = new File(base + ".aep");
        if (!app.project.file) {
            if (target.exists && !app.project.numItems) app.open(target);
            else for (var i = 2; target.exists; i++) target = new File(base + " " + i + ".aep");
        }
        var missing = {}, names = [], look = text(root + id + "/scene.tsv");
        var comp = look ? buildScene(id, look, missing) : compose(id);
        for (var part in missing) names.push(part);
        // Premiere finds a composition by its name.
        for (var name = comp.name, n = 1, taken = true; taken;) {
            taken = false;
            for (var k = 1; k <= app.project.numItems && !taken; k++) {
                var other = app.project.item(k);
                taken = other instanceof CompItem && other !== comp && other.name === comp.name;
            }
            if (taken) comp.name = name + " " + (++n);
        }
        if (app.project.file) app.project.save();
        else app.project.save(target);
        write(root + id + "/comp.tsv", encodeURIComponent(app.project.file.fsName) + "\t" + encodeURIComponent(comp.name) +
            (names.length ? "\t" + encodeURIComponent(names.join(", ")) : ""));
        say("Live in Premiere \u00b7 " + comp.name + (names.length ? "\nNot transferred: " + names.join(", ") : ""));
    }
    var seen;
    function tick() {
        try {
            var queue = new File(root + "link.txt"), ids = [];
            if (queue.exists) {
                ids = text(root + "link.txt").split(/\s+/);
                queue.remove();
            }
            for (var i = 0; i < ids.length; i++) {
                try { if (ids[i]) live(ids[i]); }
                catch (error) {
                    say("Error: " + error.message);
                    // Premiere's panel shows it.
                    write(root + ids[i] + "/error.txt", encodeURIComponent(error.message));
                }
            }
            // Premiere refreshes the linked clips of this project after each change.
            var now = app.project.file ? encodeURIComponent(app.project.file.fsName) + "\t" + app.project.revision : "";
            if (now && seen !== undefined && now !== seen) write(root + "edited.txt", now);
            seen = now;
        } catch (e) { say("Error: " + e.message); }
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
            say("Rendering " + job.name);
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
                say(notified ? "Ready in Premiere \u00b7 " + movie.name :
                    "Ready. Click Import finished renders in Premiere.");
            } catch (e) {
                if (/\.tmp$/.test(temp.name)) temp.remove();
                say("Error: " + e.message);
            }
            $.global.nuxLinkPending = false;
            $.global.nuxLinkCheck = null;
        };
        $.global.nuxLinkCheck();
    }
    refresh.onClick = guarded(reload);
    build.onClick = guarded(function () {
        if (!list.selection) throw Error("Refresh and choose a selection first.");
        compose(list.selection.job);
    });
    send.onClick = guarded(publish);
    panel.onResizing = panel.onResize = function () { this.layout.resize(); };
    refresh.onClick();
    panel.layout.layout(true);
    if (panel instanceof Window) panel.show();
    listen();
    // One task per session, also after the panel is closed and opened again.
    function listen() {
        if (!app.scheduleTask) return;
        if ($.global.nuxLinkTask) app.cancelTask($.global.nuxLinkTask);
        $.global.nuxLinkTick = tick;
        $.global.nuxLinkTask = app.scheduleTask("$.global.nuxLinkTick()", 400, true);
    }
}(this));
