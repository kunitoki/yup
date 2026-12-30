# ==============================================================================
#
#   This file is part of the YUP library.
#   Copyright (c) 2026 - kunitoki@gmail.com
#
#   YUP is an open source library subject to open-source licensing.
#
#   The code included in this file is provided under the terms of the ISC license
#   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
#   to use, copy, modify, and/or distribute this software for any purpose with or
#   without fee is hereby granted provided that the above copyright notice and
#   this permission notice appear in all copies.
#
#   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
#   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
#   DISCLAIMED.
#
# ==============================================================================

import re
from importlib.metadata import PackageNotFoundError, distribution

import pytest


def test_pypi_readme_links():
    try:
        wheel = distribution("yup-audio")
    except PackageNotFoundError:
        pytest.skip("Running against a local build")
    if not wheel.read_text("WHEEL"):
        pytest.skip("Wheel metadata is only available after installation")

    description = wheel.metadata["Description"]
    assert not re.search(r'(?:\]\(|(?:href|src|srcset)=")(?:\./|#)', description)
    assert 'src="https://raw.githubusercontent.com/kunitoki/yup/' in description
    assert "](https://raw.githubusercontent.com/kunitoki/yup/" in description
    assert "](https://github.com/kunitoki/yup/tree/" in description
    assert "](https://github.com/kunitoki/yup/blob/" in description
    assert "](https://pypi.org/project/yup-audio/)" in description
