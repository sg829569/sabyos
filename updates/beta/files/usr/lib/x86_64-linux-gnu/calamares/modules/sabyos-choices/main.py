#!/usr/bin/env python3
"""Read the netinstall check-box choices for sabyOS.

Calamares netinstall stores the selected packages in the global storage key
"packageOperations". This job collects the package names, saves them for the
sabyos-components job, and clears packageOperations so the normal packages
module does not try to install optional apps one by one without apt-get update.
sabyos-components then installs them with one correct apt-get update/install.
"""

import libcalamares


def _collect(value, packages):
    if isinstance(value, str):
        if value.strip():
            packages.append(value.strip())
    elif isinstance(value, dict):
        for key in ("package", "name"):
            if isinstance(value.get(key), str) and value[key].strip():
                packages.append(value[key].strip())
                break
        else:
            for item in value.values():
                _collect(item, packages)
    elif isinstance(value, (list, tuple)):
        for item in value:
            _collect(item, packages)


def run():
    packages = []
    try:
        ops = libcalamares.globalstorage.value("packageOperations")
    except Exception:
        ops = None
    _collect(ops, packages)
    # Also read the old packagechooser selection if it exists (compatibility).
    chosen = ""
    for key in ("packagechooser_packagechooser",
                "packagechooser_sabyos-components",
                "packagechooser"):
        try:
            value = libcalamares.globalstorage.value(key)
        except Exception:
            value = None
        if value:
            chosen = value if isinstance(value, str) else ",".join(value)
            break
    seen = []
    for item in packages:
        if item not in seen:
            seen.append(item)
    libcalamares.utils.debug("sabyOS choices (packages): %r packagechooser: %r" % (seen, chosen))
    try:
        libcalamares.globalstorage.insert("sabyos_choices_packages", seen)
        libcalamares.globalstorage.insert("sabyos_choices_packagechooser", chosen)
        # Stop the packages module from installing these one by one.
        libcalamares.globalstorage.insert("packageOperations", [])
    except Exception as exc:
        libcalamares.utils.warning("sabyOS choices: could not save choices: %s" % exc)
    return None
