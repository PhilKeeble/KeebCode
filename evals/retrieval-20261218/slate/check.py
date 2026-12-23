from importer import import_record
assert import_record("ONe| two |THREE|") == ("one", "two", "three")
assert import_record("A|b|C") == ("a", "b", "c")
print("Slate acceptance passed")
