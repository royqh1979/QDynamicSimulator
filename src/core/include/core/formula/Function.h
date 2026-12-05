#pragma once

#include <cstddef>
#include <QString>
#include <QStringList>

namespace qds::core {

enum class FunctionId {
    Unknown,
    Abs,
    Arccos,
    Arcsin,
    Arctan,
    Cos,
    Cosh,
    Sinh,
    Tanh,
    GammaLn,
    Integer,
    Quantum,
    Power,
    Modulo,
    Prod,
    Elmcount,
    Exp,
    Infinity,
    Int,
    Ln,
    Log,
    Log10,
    Max,
    Min,
    Pi,
    Sin,
    Sqrt,
    Tan,
    Xidz,
    Zidz,
    Exprnd,
    Lognormal,
    Normal,
    Poisson,
    Random,
    Delay,
    Delay1,
    Delay3,
    DelayN,
    DelayP,
    Forecast,
    Trend,
    Npv,
    Npve,
    Smooth,
    Smooth3,
    SmoothN,
    Pulse,
    VensimPulse,
    PulseTrain,
    Ramp,
    Step,
    XIfMissing,
    TimeShift,
    Cumulate,
    CumulateF,
    GetDataAtTime,
    GetDataBetweenTimes,
    GetDataFirstTime,
    GetDataLastTime,
    GetDataTotalPoints,
    GetDataMin,
    GetDataMax,
    GetDataMean,
    GetDataMedian,
    GetDataStdv,
    GetVdfData,
    GetDirectData,
    Dt,
    StartTime,
    StopTime,
    Time,
    Initial,
    Reinitial,
    Previous,
    Self,
    Mean,
    Rank,
    Size,
    Stddev,
    Sum,
    IfThenElse,
    SampleIfTrue,
    Integ,
    Lookup,
    LookupExtrapolate,
    LookupForward,
    LookupBackward,
    LookupArea,
    LookupInvert,
    LookupSlope,
    WithLookup,
    VectorElmMap,
    VectorLookup,
    VectorSelect,
    VectorSortOrder,
    VectorRank,
    VectorReorder,
    InvertMatrix,
    AllocateByPriority,
    AllocateAvailable,
    AllocP,
    MarketP,
    DemandAtPrice,
    SupplyAtPrice,
    ActiveInitial,
    ShiftIfTrue,
    DelayConveyor,
    DelayBatch,
    QueueFifo,
    QueueAgeAverage,
    QueueAgeOldest,
    QueueAgeInRange,
    Simultaneous,
    FindZero,
    DepreciateBySchedule,
    DepreciateStraightline,
    InternalRateOfReturn,
    Random01,
    RandomExponential,
    RandomGamma,
    RandomUniform,
    RandomWeibull,
    RandomBinomial,
    RandomNegativeBinomial,
    RandomNormal,
    RandomPoisson,
    RandomBeta,
    RandomTriangular,
    RandomLookup
};

enum class FunctionStateKind {
    None,
    CachedValue,
    Delay,
    IntegratedState,
    ArrayShift,
    QueueState,
    ConveyorState,
    Simultaneous,
    FindZero,
    Depreciation,
    Irr
};

enum class FunctionOutputDependency {
    Algebraic,
    StoredState
};

enum class FunctionArgumentPhase {
    Caller,
    Initialization,
    Rate,
    Commit,
    RuntimeCaller
};

struct FunctionArgumentDependency {
    FunctionArgumentPhase phase = FunctionArgumentPhase::Caller;
    bool alsoRate = false;
    bool initializationFallback = false;
};

struct FunctionDependencySpec {
    FunctionOutputDependency output = FunctionOutputDependency::Algebraic;
    bool requiresSplitScheduling = false;
    const FunctionArgumentDependency *arguments = nullptr;
};

struct FunctionSignature {
    std::size_t minArguments = 0;
    std::size_t maxArguments = 0;
    FunctionId id = FunctionId::Unknown;
    FunctionStateKind stateKind = FunctionStateKind::None;
    bool simulationSupported = false;
    std::size_t outputCount = 0;
    bool inlineSafe = false;
    FunctionDependencySpec dependency;
};

const FunctionSignature *findFunctionSignature(const QString &nameKey);
QStringList builtinFunctionNames();
bool isDataQueryFunction(FunctionId id);
bool isExternalDataFunction(FunctionId id);

} // namespace qds::core
