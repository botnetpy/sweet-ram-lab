/* Numeric tags used by the published XNU 8796.101.5 data model.
 * For source-level tests with project-owned records only. These values
 * neither describe an Apple binary ABI nor authorize a module class. */
#ifndef SWEET_TC_POLICY_H
#define SWEET_TC_POLICY_H
#if !defined(SWEET_SOURCE_CONTRACT) || SWEET_SOURCE_CONTRACT != 1 || defined(KERNEL)
#error This interface is isolated from the release kernel
#endif
#include <stdint.h>
enum { kTCEntryHashSize = 20, kUUIDSize = 16 };
typedef uint8_t TCType_t;
typedef uint8_t TCQueryType_t;
typedef uint64_t TCCapabilities_t;

enum {
    kTCTypeStatic = 0, kTCTypeEngineering = 1, kTCTypeLegacy = 2,
    kTCTypeDTRS = 3, kTCTypeLTRS = 4,
    kTCTypeCryptex1BootOS = 13, kTCTypeCryptex1BootApp = 14,
    kTCTypeInvalid = 255
};
enum { kTCQueryTypeAll = 0, kTCQueryTypeStatic = 1, kTCQueryTypeLoadable = 2,
       kTCQueryTypeTotal = 3 };
enum { kTCCapabilityNone = 0, kTCCapabilityHashType = 1,
       kTCCapabilityFlags = 2, kTCCapabilityConstraintsCategory = 4 };
enum { kTCReturnSuccess = 0, kTCReturnError = 1, kTCReturnDuplicate = 35,
       kTCReturnNotFound = 36 };
typedef struct sweet_tc_result {
    uint8_t component;
    uint8_t error;
    uint16_t uniqueError;
} TCReturn_t;

/* There is deliberately no guessed class count or default entitlement
 * table. A provider must supply the current policy and authenticate payloads. */
#endif
