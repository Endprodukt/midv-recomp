# The PCI IDE controller of the Seattle board (California Speed): MAME's ide_pci_device, bus-master IDE and ATA hard
# disk, ported to a standalone class (src/machine/pci_ide.*). The disk is a CHD (target chd); timers: mame_sched (machine).
add_library(pci_ide STATIC src/machine/pci_ide.cpp)
target_include_directories(pci_ide PUBLIC src)
target_link_libraries(pci_ide PUBLIC chd machine)
target_compile_features(pci_ide PUBLIC cxx_std_20)

# development tool (headless): PCI setup, IDENTIFY, PIO and bus-master DMA reads from the CHD, overlay writes
add_executable(idetest tools/idetest/idetest.cpp)
target_link_libraries(idetest PRIVATE pci_ide)
