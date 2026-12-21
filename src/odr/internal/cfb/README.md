# CFB implementation

CFB is the Microsoft Compound File Binary File Format. The reader is own code
in `cfb_impl.*`. `cfb_writer.*` writes a new version 3 file; OOXML uses it
for the container of a document saved with a password.

## Features

- [x] from memory
- [x] from file
- [x] list entries
- [x] read as stream
- [x] write a new file
- [ ] save an opened one (`CfbArchive::save` throws `UnsupportedOperation`)

## References

- [[MS-CFB]: Compound File Binary File Format](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-cfb)
- [microsoft/compoundfilereader](https://github.com/microsoft/compoundfilereader)
- Related: [libgsf](https://developer.gnome.org/gsf/), [openmcdf](https://github.com/ironfede/openmcdf) (C#)
