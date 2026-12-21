import sys

import pytest
import yup

#==================================================================================================

def test_new_object_has_no_properties():
    obj = yup.DynamicObject()

    assert not obj.hasProperty("anything")
    assert not obj.hasMethod("anything")

#==================================================================================================

def test_set_and_get_property():
    obj = yup.DynamicObject()

    obj.setProperty("count", 42)

    assert obj.hasProperty("count")
    assert obj.getProperty("count") == 42

#==================================================================================================

def test_property_values_keep_their_type():
    obj = yup.DynamicObject()

    obj.setProperty("intValue", 7)
    obj.setProperty("floatValue", 1.5)
    obj.setProperty("stringValue", "text")

    assert obj.getProperty("intValue") == 7
    assert obj.getProperty("floatValue") == 1.5
    assert obj.getProperty("stringValue") == "text"

#==================================================================================================

@pytest.mark.parametrize("value", [2**40, -(2**40), 2**63 - 1, -(2**63), [], [[]], None,
                                   {"items": [2**40, -(2**40), [], None]}])
def test_property_round_trip(value):
    obj = yup.DynamicObject()
    obj.setProperty("value", value)
    assert obj.getProperty("value") == value


def test_empty_tuple_is_an_array():
    obj = yup.DynamicObject()
    obj.setProperty("value", ())
    assert obj.getProperty("value") == []


@pytest.mark.parametrize("value", [2**63, -(2**63) - 1, {"items": [2**70]}])
def test_integer_overflow_leaves_property_unchanged(value):
    obj = yup.DynamicObject()
    obj.setProperty("value", 7)
    with pytest.raises(OverflowError):
        obj.setProperty("value", value)
    assert obj.getProperty("value") == 7


def test_recursive_property_raises_instead_of_overflowing_the_stack():
    obj = yup.DynamicObject()
    items = []
    items.append({"items": items})
    with pytest.raises(RecursionError):
        obj.setProperty("value", items)
    assert not obj.hasProperty("value")


def test_missing_properties_return_owned_none():
    obj = yup.DynamicObject()
    assert obj.getProperty("missing") is None
    before = sys.getrefcount(None)
    for _ in range(100):
        obj.getProperty("missing")
    after = sys.getrefcount(None)
    assert after == before


def test_missing_property_returns_the_default():
    obj = yup.DynamicObject()

    assert obj.getProperty("missing", "fallback") == "fallback"

#==================================================================================================

def test_setting_a_property_twice_keeps_the_last_value():
    obj = yup.DynamicObject()

    obj.setProperty("value", 1)
    obj.setProperty("value", 2)

    assert obj.getProperty("value") == 2

#==================================================================================================

def test_remove_property():
    obj = yup.DynamicObject()
    obj.setProperty("name", "value")

    obj.removeProperty("name")

    assert not obj.hasProperty("name")

#==================================================================================================

def test_clear_removes_every_property():
    obj = yup.DynamicObject()
    obj.setProperty("a", 1)
    obj.setProperty("b", "two")

    obj.clear()

    assert not obj.hasProperty("a")
    assert not obj.hasProperty("b")
