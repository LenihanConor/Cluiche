#pragma once

#include <cstdint>

namespace Dia
{
    namespace Rules
    {
        // Moves the caller's data view onto one instance. Called before that instance's guards and actions.
        class IInstanceCursor
        {
        public:
            virtual ~IInstanceCursor() = default;
            virtual void SetInstance(uint32_t instance) = 0;
        };

        struct RuleTrigger
        {
            uint32_t instance;
            uint32_t ruleIndex;
        };

        struct BatchState
        {
            float* counters;        // [ruleIndex * instanceCount + instance]; size ruleCount * instanceCount
            uint32_t instanceCount;
        };

        struct BatchOptions
        {
            uint32_t firstInstance = 0;
            uint32_t endInstance = 0;                       // 0 means instanceCount
            const uint8_t* ruleMask = nullptr;              // [ruleIndex]; 0 skips the rule
            const uint8_t* instanceMask = nullptr;          // [instance]; 0 skips the instance
            float incrementScale = 1.f;
            const float* instanceIncrementScale = nullptr;  // [instance]
            const uint8_t* instanceScaleRuleMask = nullptr; // [ruleIndex]; nonzero applies instanceIncrementScale
        };

        struct BatchResult
        {
            uint32_t evaluated = 0;
            uint32_t passed = 0;
            uint32_t failed = 0;
            uint32_t triggered = 0;
            uint32_t triggerOverflow = 0;
        };

    } // namespace Rules
} // namespace Dia
