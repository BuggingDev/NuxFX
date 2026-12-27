# Influx for After Effects and Premiere

Close both editors and put the current PremiereNux and NuxFX checkouts side by side.
Install 7-Zip and get the [Windows ZIP from Autokroma](https://www.autokroma.com/Influx/Download).
Use a trusted package and follow the vendor's license terms. From NuxFX, preview
and then install the five MediaCore files in each prefix.

~~~sh
scripts/nuxlink.py --influx ~/Downloads/Influx_v1.7.1_Windows.zip --dry-run
scripts/nuxlink.py --influx ~/Downloads/Influx_v1.7.1_Windows.zip
~~~

For a different checkout location, add `--premiere-repo PATH`. To remove both managed copies, use
`scripts/nuxlink.py --remove-influx`. These actions leave panel pairing and media alone. Existing or modified files
are protected. NuxLink accepts .influx sources when both hosts have the importer.

Influx 1.4.2 disabled itself on both 27.0.1 hosts. Version 1.7.1 in trial mode
read audio and video from four short .influx test files. NukeAV imported the same
media faster. An additional plain AAC MP4 attempt stalled at GPU initialization.
See [the comparison and limitations](https://github.com/BuggingDev/PremiereNux/blob/main/INFLUX.md).
