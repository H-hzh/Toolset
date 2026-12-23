QT += core testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tst_copy_safety

INCLUDEPATH += $$PWD/../src

SOURCES += \
    tst_copy_safety.cpp \
    ../src/core/copyservice.cpp \
    ../src/core/copyworker.cpp

HEADERS += \
    ../src/common/pathutils.h \
    ../src/core/copyplan.h \
    ../src/core/copyservice.h \
    ../src/core/copyworker.h
