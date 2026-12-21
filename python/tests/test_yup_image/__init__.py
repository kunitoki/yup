import pytest

import common

import yup

if not hasattr(yup, "ImagePixelData"):
    pytest.skip(allow_module_level=True)