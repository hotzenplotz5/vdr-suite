# yaVDR 2.8.4 RESTfulAPI EPG patch

Optional package overlay for yavdr/vdr-plugin-restfulapi at
1962a93c5a2e465bf504bf9d490c55e9827143d8. No daemon rebuild is required.
Apply the patch with strip level 1 and zero fuzz to the unpacked package.
Run `python3 test_epg.py /path/to/patched/source` before rebuilding the plugin.

The all-channel JSON path takes an ordered ID snapshot and revalidates each
channel under timers, channels and schedules read locks. Each channel is
consistent individually. A deleted channel may disappear during collection,
and a newly added one is picked up on the next request. The complete response
does not represent one atomic VDR state. Existing range selection stays on
the original path. Components, content codes and optional event details
are copied before release. Image matching and JSON output use owned data.

For bulk requests taking at least 250 ms, RESTFULAPI_EPG_SNAPSHOT reports
the peak measured per-channel timer read section in microseconds, collection
and finalization (including image matching) in milliseconds. One slow scraper
call can still delay a channel. Neither the peak nor total HTTP time measures
the input queue. Check navigation during several full warmups and compare
event counts, descriptions, components, timers, images and scraper results.

The fixture compiles the patched selection logic against synthetic schedules
and scoped guards. A real package build and interactive test remain necessary.
