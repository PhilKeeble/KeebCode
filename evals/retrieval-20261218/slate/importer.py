from sdk import normalize, decode

def import_record(value):
    return decode(normalize(value))
