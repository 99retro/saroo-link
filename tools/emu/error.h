#pragma once
#define YAB_ERR_CANNOTINIT 1
#define YAB_ERR_OTHER 2
void YabSetError(int type, const void *extra);
