cmake_minimum_required(VERSION 3.21)

# This is a small build wrapper around upstream QZXing. Upstream only ships
# qmake files, and its CMake file is Qt5-only and builds the decoder too.
# PhoneTransferPanel only needs QZXing's QR encoder, so compile that subset.
#
# Source: https://github.com/ftylitak/qzxing
# Version: v3.3.0 (6ea2b31e26db9d43db027ba207f5c73dc9d759fc)
# License: Apache-2.0, see LICENSE.

project(QZXingEncoder LANGUAGES CXX)

if(NOT TARGET Qt6::Core)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui)
endif()

set(QZXING_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(ZXING_SRC "${QZXING_SRC}/zxing/zxing")

add_library(qzxing STATIC
    # QZXing's public encoder API.
    "${QZXING_SRC}/QZXing.cpp"
    "${QZXING_SRC}/QZXing.h"
    "${QZXING_SRC}/CameraImageWrapper.cpp"
    "${QZXING_SRC}/ImageHandler.cpp"

    # ZXing core needed by QZXing.cpp.
    "${ZXING_SRC}/ResultIO.cpp"
    "${ZXING_SRC}/InvertedLuminanceSource.cpp"
    "${ZXING_SRC}/ChecksumException.cpp"
    "${ZXING_SRC}/ResultPointCallback.cpp"
    "${ZXING_SRC}/ResultPoint.cpp"
    "${ZXING_SRC}/Result.cpp"
    "${ZXING_SRC}/ResultMetadata.cpp"
    "${ZXING_SRC}/Reader.cpp"
    "${ZXING_SRC}/MultiFormatReader.cpp"
    "${ZXING_SRC}/LuminanceSource.cpp"
    "${ZXING_SRC}/FormatException.cpp"
    "${ZXING_SRC}/Exception.cpp"
    "${ZXING_SRC}/DecodeHints.cpp"
    "${ZXING_SRC}/BinaryBitmap.cpp"
    "${ZXING_SRC}/Binarizer.cpp"
    "${ZXING_SRC}/BarcodeFormat.cpp"
    "${ZXING_SRC}/ReaderException.cpp"
    "${ZXING_SRC}/IllegalStateException.cpp"
    "${ZXING_SRC}/NotFoundException.cpp"
    "${ZXING_SRC}/WriterException.cpp"
    "${ZXING_SRC}/common/StringUtils.cpp"
    "${ZXING_SRC}/common/Str.cpp"
    "${ZXING_SRC}/common/PerspectiveTransform.cpp"
    "${ZXING_SRC}/common/IllegalArgumentException.cpp"
    "${ZXING_SRC}/common/HybridBinarizer.cpp"
    "${ZXING_SRC}/common/GridSampler.cpp"
    "${ZXING_SRC}/common/GreyscaleRotatedLuminanceSource.cpp"
    "${ZXING_SRC}/common/GreyscaleLuminanceSource.cpp"
    "${ZXING_SRC}/common/GlobalHistogramBinarizer.cpp"
    "${ZXING_SRC}/common/DetectorResult.cpp"
    "${ZXING_SRC}/common/DecoderResult.cpp"
    "${ZXING_SRC}/common/CharacterSetECI.cpp"
    "${ZXING_SRC}/common/BitSource.cpp"
    "${ZXING_SRC}/common/BitMatrix.cpp"
    "${ZXING_SRC}/common/BitArray.cpp"
    "${ZXING_SRC}/common/BitArrayIO.cpp"
    "${ZXING_SRC}/common/detector/WhiteRectangleDetector.cpp"
    "${ZXING_SRC}/common/detector/MonochromeRectangleDetector.cpp"
    "${ZXING_SRC}/common/reedsolomon/ReedSolomonException.cpp"
    "${ZXING_SRC}/common/reedsolomon/ReedSolomonDecoder.cpp"
    "${ZXING_SRC}/common/reedsolomon/GenericGFPoly.cpp"
    "${ZXING_SRC}/common/reedsolomon/GenericGF.cpp"
    "${ZXING_SRC}/multi/MultipleBarcodeReader.cpp"
    "${ZXING_SRC}/multi/GenericMultipleBarcodeReader.cpp"
    "${ZXING_SRC}/multi/ByQuadrantReader.cpp"

    # QR encoder and its small dependencies.
    "${ZXING_SRC}/qrcode/QRVersion.cpp"
    "${ZXING_SRC}/qrcode/QRFormatInformation.cpp"
    "${ZXING_SRC}/qrcode/QRErrorCorrectionLevel.cpp"
    "${ZXING_SRC}/qrcode/decoder/QRMode.cpp"
    "${ZXING_SRC}/qrcode/encoder/ByteMatrix.cpp"
    "${ZXING_SRC}/qrcode/encoder/QREncoder.cpp"
    "${ZXING_SRC}/qrcode/encoder/MaskUtil.cpp"
    "${ZXING_SRC}/qrcode/encoder/MatrixUtil.cpp"
    "${ZXING_SRC}/qrcode/encoder/QRCode.cpp"
    "${ZXING_SRC}/EncodeHint.cpp"
    "${ZXING_SRC}/UnsupportedEncodingException.cpp"
    "${ZXING_SRC}/common/reedsolomon/ReedSolomonEncoder.cpp"
)

set_target_properties(qzxing PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC OFF
)

target_include_directories(qzxing SYSTEM
    PUBLIC
        "${QZXING_SRC}"
        "${QZXING_SRC}/zxing"
)

target_compile_definitions(qzxing
    PUBLIC
        QZXING_LIBRARY
        DISABLE_LIBRARY_FEATURES
        ENABLE_ENCODER_GENERIC
        ENABLE_ENCODER_QR_CODE
        NO_ICONV
)

target_link_libraries(qzxing PUBLIC Qt6::Core Qt6::Gui)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Upstream is intentionally not modified, so don't let its warnings drown
    # out diagnostics from PhoneTransferPanel itself.
    target_compile_options(qzxing PRIVATE -w)
endif()
