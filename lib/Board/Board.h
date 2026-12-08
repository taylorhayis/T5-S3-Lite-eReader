#pragma once

#if defined(BOARD_T5S3_PRO) || defined(BOARD_T5S3)
#include <BoardT5S3.h>
namespace Board = BoardT5S3;
namespace BoardPins = BoardT5S3Pins;
#else
#error "Select the t5s3-pro environment in platformio.ini"
#endif
