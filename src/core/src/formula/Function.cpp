#include <core/formula/Function.h>

#include <QHash>

#include <algorithm>
#include <array>

namespace qds::core {
namespace {

constexpr std::array<FunctionArgumentDependency, 2> activeInitialArguments {{
    {FunctionArgumentPhase::RuntimeCaller},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec activeInitialDependency {
    FunctionOutputDependency::Algebraic, false, activeInitialArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 2> simultaneousArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec simultaneousDependency {
    FunctionOutputDependency::Algebraic, false, simultaneousArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 5> depreciateScheduleArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec depreciateScheduleDependency {
    FunctionOutputDependency::Algebraic, false, depreciateScheduleArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 4> depreciateStraightlineArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec depreciateStraightlineDependency {
    FunctionOutputDependency::Algebraic, false, depreciateStraightlineArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 2> integArguments {{
    {FunctionArgumentPhase::Rate},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec integDependency {
    FunctionOutputDependency::StoredState, false, integArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 3> forecastArguments {{
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::RuntimeCaller}
}};
constexpr FunctionDependencySpec forecastDependency {
    FunctionOutputDependency::Algebraic, false, forecastArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 3> trendArguments {{
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec trendDependency {
    FunctionOutputDependency::Algebraic, false, trendArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 3> materialDelayArguments {{
    {FunctionArgumentPhase::Rate, false, true},
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec materialDelayDependency {
    FunctionOutputDependency::StoredState, true, materialDelayArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 4> netPresentValueArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Caller}
}};
constexpr FunctionDependencySpec netPresentValueDependency {
    FunctionOutputDependency::Algebraic, false, netPresentValueArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 3> informationDelayArguments {{
    {FunctionArgumentPhase::Rate, false, true},
    {FunctionArgumentPhase::Initialization, true},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec informationDelayDependency {
    FunctionOutputDependency::StoredState, true, informationDelayArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 4> materialDelayNArguments {{
    {FunctionArgumentPhase::Rate},
    {FunctionArgumentPhase::Caller, true},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec materialDelayNDependency {
    FunctionOutputDependency::StoredState, true, materialDelayNArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 4> informationDelayNArguments {{
    {FunctionArgumentPhase::Rate},
    {FunctionArgumentPhase::Initialization, true},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec informationDelayNDependency {
    FunctionOutputDependency::StoredState, true, informationDelayNArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 3> fixedDelayArguments {{
    {FunctionArgumentPhase::Rate, false, true},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec fixedDelayDependency {
    FunctionOutputDependency::StoredState, true, fixedDelayArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 1> initialArguments {{
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec initialDependency {
    FunctionOutputDependency::StoredState, false, initialArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 2> previousArguments {{
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec previousDependency {
    FunctionOutputDependency::StoredState, false, previousArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 3> sampleArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec sampleDependency {
    FunctionOutputDependency::Algebraic, false, sampleArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 5> arrayShiftArguments {{
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Commit}
}};
constexpr FunctionDependencySpec arrayShiftDependency {
    FunctionOutputDependency::StoredState, false, arrayShiftArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 6> conveyorArguments {{
    {FunctionArgumentPhase::Rate},
    {FunctionArgumentPhase::Rate},
    {FunctionArgumentPhase::Rate},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec conveyorDependency {
    FunctionOutputDependency::StoredState, true, conveyorArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 6> delayBatchArguments {{
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec delayBatchDependency {
    FunctionOutputDependency::StoredState, false, delayBatchArguments.data()
};

constexpr std::array<FunctionArgumentDependency, 5> queueFifoArguments {{
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Commit},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization},
    {FunctionArgumentPhase::Initialization}
}};
constexpr FunctionDependencySpec queueFifoDependency {
    FunctionOutputDependency::StoredState, false, queueFifoArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 2> queueAgeAverageArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Caller}
}};
constexpr FunctionDependencySpec queueAgeAverageDependency {
    FunctionOutputDependency::StoredState, false, queueAgeAverageArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 1> queueAgeOldestArguments {{
    {FunctionArgumentPhase::Caller}
}};
constexpr FunctionDependencySpec queueAgeOldestDependency {
    FunctionOutputDependency::StoredState, false, queueAgeOldestArguments.data()
};
constexpr std::array<FunctionArgumentDependency, 3> queueAgeRangeArguments {{
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Caller},
    {FunctionArgumentPhase::Caller}
}};
constexpr FunctionDependencySpec queueAgeRangeDependency {
    FunctionOutputDependency::StoredState, false, queueAgeRangeArguments.data()
};

} // namespace

const QHash<QString, FunctionSignature> &functionSignatures()
{
    using Id = FunctionId;
    using State = FunctionStateKind;
    static const QHash<QString, FunctionSignature> signatures {
        {"abs", {1, 1, Id::Abs, State::None, true, 0, true}},
        {"arccos", {1, 1, Id::Arccos, State::None, true, 0, true}},
        {"arcsin", {1, 1, Id::Arcsin, State::None, true, 0, true}},
        {"arctan", {1, 1, Id::Arctan, State::None, true, 0, true}},
        {"cos", {1, 1, Id::Cos, State::None, true, 0, true}},
        {"cosh", {1, 1, Id::Cosh, State::None, true, 0, true}},
        {"sinh", {1, 1, Id::Sinh, State::None, true, 0, true}},
        {"tanh", {1, 1, Id::Tanh, State::None, true, 0, true}},
        {"gamma_ln", {1, 1, Id::GammaLn, State::None, true, 0, true}},
        {"integer", {1, 1, Id::Integer, State::None, true, 0, true}},
        {"quantum", {2, 2, Id::Quantum, State::None, true, 0, true}},
        {"power", {2, 2, Id::Power, State::None, true, 0, true}},
        {"modulo", {2, 2, Id::Modulo, State::None, true, 0, true}},
        {"prod", {1, 1, Id::Prod, State::None, true, 0, true}},
        {"elmcount", {1, 1, Id::Elmcount, State::None, true, 0, true}},
        {"vmax", {1, 1, Id::Max, State::None, true, 0, true}},
        {"vmin", {1, 1, Id::Min, State::None, true, 0, true}},
        {"exp", {1, 1, Id::Exp, State::None, true, 0, true}},
        {"inf", {0, 0, Id::Infinity, State::None, true, 0, true}},
        {"int", {1, 1, Id::Int, State::None, true, 0, true}},
        {"ln", {1, 1, Id::Ln, State::None, true, 0, true}},
        {"log10", {1, 1, Id::Log10, State::None, true, 0, true}},
        {"max", {1, 2, Id::Max, State::None, true, 0, true}},
        {"min", {1, 2, Id::Min, State::None, true, 0, true}},
        {"pi", {0, 0, Id::Pi, State::None, true, 0, true}},
        {"sin", {1, 1, Id::Sin, State::None, true, 0, true}},
        {"sqrt", {1, 1, Id::Sqrt, State::None, true, 0, true}},
        {"tan", {1, 1, Id::Tan, State::None, true, 0, true}},
        {"xidz", {3, 3, Id::Xidz, State::None, true, 0, true}},
        {"zidz", {2, 2, Id::Zidz, State::None, true, 0, true}},
        {"exprnd", {1, 2, Id::Exprnd, State::None, true}},
        {"lognormal", {2, 3, Id::Lognormal, State::None, true}},
        {"normal", {2, 3, Id::Normal, State::None, true}}, {"poisson", {1, 2, Id::Poisson, State::None, true}},
        {"random", {2, 3, Id::Random, State::None, true}},
        {"delay", {2, 3, Id::Delay, State::Delay, true, 0, false, fixedDelayDependency}},
        {"delay_fixed", {3, 3, Id::Delay, State::Delay, true, 0, false, fixedDelayDependency}},
        {"delay1", {2, 3, Id::Delay1, State::Delay, true, 0, false, materialDelayDependency}},
        {"delay1i", {3, 3, Id::Delay1, State::Delay, true, 0, false, materialDelayDependency}},
        {"delay3", {2, 3, Id::Delay3, State::Delay, true, 0, false, materialDelayDependency}},
        {"delay3i", {3, 3, Id::Delay3, State::Delay, true, 0, false, materialDelayDependency}},
        {"delayn", {4, 4, Id::DelayN, State::Delay, true, 0, false, materialDelayNDependency}},
        {"delayp", {2, 2, Id::DelayP, State::Delay, true, 1, false, materialDelayDependency}},
        {"forcst", {3, 3, Id::Forecast, State::IntegratedState, true, 0, false, forecastDependency}},
        {"forecast", {3, 3, Id::Forecast, State::IntegratedState, true, 0, false, forecastDependency}},
        {"smth1", {2, 3, Id::Smooth, State::Delay, true, 0, false, informationDelayDependency}},
        {"smth3", {2, 3, Id::Smooth3, State::Delay, true, 0, false, informationDelayDependency}},
        {"smthn", {4, 4, Id::SmoothN, State::Delay, true, 0, false, informationDelayNDependency}},
        {"smoothi", {3, 3, Id::Smooth, State::Delay, true, 0, false, informationDelayDependency}},
        {"trend", {3, 3, Id::Trend, State::IntegratedState, true, 0, false, trendDependency}},
        {"npv", {4, 4, Id::Npv, State::IntegratedState, true, 0, false, netPresentValueDependency}},
        {"npve", {4, 4, Id::Npve, State::IntegratedState, true, 0, false, netPresentValueDependency}},
        {"depreciate_by_schedule", {5, 5, Id::DepreciateBySchedule, State::Depreciation, true, 0, false, depreciateScheduleDependency}},
        {"depreciate_straightline", {4, 4, Id::DepreciateStraightline, State::Depreciation, true, 0, false, depreciateStraightlineDependency}},
        {"internal_rate_of_return", {4, 4, Id::InternalRateOfReturn, State::Irr, true, 0, false, depreciateStraightlineDependency}},
        {"pulse", {2, 3, Id::Pulse, State::None, true}},
        {"vensim_pulse", {2, 2, Id::VensimPulse, State::None, true}},
        {"pulse_train", {4, 4, Id::PulseTrain, State::None, true}},
        {"ramp", {3, 3, Id::Ramp, State::None, true}}, {"step", {2, 2, Id::Step, State::None, true}},
        {"x_if_missing", {2, 2, Id::XIfMissing, State::None, false}},
        {"time_shift", {2, 2, Id::TimeShift, State::None, false}},
        {"cumulate", {1, 1, Id::Cumulate, State::None, false}},
        {"cumulatef", {1, 1, Id::CumulateF, State::None, false}},
        {"get_data_at_time", {2, 2, Id::GetDataAtTime, State::None, true}},
        {"get_data_between_times", {3, 3, Id::GetDataBetweenTimes, State::None, true}},
        {"get_data_first_time", {1, 1, Id::GetDataFirstTime, State::None, true}},
        {"get_data_last_time", {1, 1, Id::GetDataLastTime, State::None, true}},
        {"get_data_total_points", {1, 1, Id::GetDataTotalPoints, State::None, true}},
        {"get_data_min", {3, 3, Id::GetDataMin, State::None, true}},
        {"get_data_max", {3, 3, Id::GetDataMax, State::None, true}},
        {"get_data_mean", {3, 3, Id::GetDataMean, State::None, true}},
        {"get_data_median", {3, 3, Id::GetDataMedian, State::None, true}},
        {"get_data_stdv", {3, 3, Id::GetDataStdv, State::None, true}},
        {"get_vdf_data", {4, 4, Id::GetVdfData, State::None, false}},
        {"get_direct_data", {4, 4, Id::GetDirectData, State::None, false}},
        {"dt", {0, 0, Id::Dt, State::None, true}}, {"starttime", {0, 0, Id::StartTime, State::None, true}},
        {"stoptime", {0, 0, Id::StopTime, State::None, true}}, {"time", {0, 0, Id::Time, State::None, true}},
        {"init", {1, 1, Id::Initial, State::CachedValue, true, 0, false, initialDependency}},
        {"initial", {1, 1, Id::Initial, State::CachedValue, true, 0, false, initialDependency}},
        {"reinitial", {1, 1, Id::Reinitial, State::CachedValue, true, 0, false, initialDependency}},
        {"previous", {2, 2, Id::Previous, State::CachedValue, true, 0, false, previousDependency}},
        {"self", {0, 0, Id::Self, State::None, false}},
        {"mean", {1, 1, Id::Mean, State::None, true, 0, true}},
        {"rank", {2, 3, Id::Rank, State::None, true, 0, true}},
        {"size", {1, 1, Id::Size, State::None, true, 0, true}},
        {"stddev", {1, 1, Id::Stddev, State::None, true, 0, true}},
        {"sum", {1, 1, Id::Sum, State::None, true, 0, true}},
        {"if_then_else", {3, 3, Id::IfThenElse, State::None, true, 0, true}},
        {"sample_if_true", {3, 3, Id::SampleIfTrue, State::CachedValue, true, 0, false, sampleDependency}},
        {"log", {1, 2, Id::Log, State::None, true, 0, true}},
        {"integ", {2, 2, Id::Integ, State::IntegratedState, true, 0, false, integDependency}},
        {"integr", {2, 2, Id::Integ, State::IntegratedState, true, 0, false, integDependency}},
        {"smooth", {2, 3, Id::Smooth, State::Delay, true, 0, false, informationDelayDependency}},
        {"smooth3", {2, 3, Id::Smooth3, State::Delay, true, 0, false, informationDelayDependency}},
        {"smooth3i", {3, 3, Id::Smooth3, State::Delay, true, 0, false, informationDelayDependency}},
        {"lookup", {1, 2, Id::Lookup, State::None, false}},
        {"lookup_extrapolate", {2, 2, Id::LookupExtrapolate, State::None, true, 0, true}},
        {"lookup_forward", {2, 2, Id::LookupForward, State::None, true, 0, true}},
        {"lookup_backward", {2, 2, Id::LookupBackward, State::None, true, 0, true}},
        {"lookup_area", {3, 3, Id::LookupArea, State::None, true, 0, true}},
        {"lookup_invert", {2, 2, Id::LookupInvert, State::None, true}},
        {"lookup_slope", {3, 3, Id::LookupSlope, State::None, true}},
        {"with_lookup", {2, 2, Id::WithLookup, State::None, false}},
        {"vector_elm_map", {2, 2, Id::VectorElmMap, State::None, true, 0, true}},
        {"vector_lookup", {5, 5, Id::VectorLookup, State::None, true, 0, true}},
        {"vector_select", {5, 5, Id::VectorSelect, State::None, true, 0, true}},
        {"vector_sort_order", {2, 2, Id::VectorSortOrder, State::None, true, 0, true}},
        {"vector_rank", {2, 2, Id::VectorRank, State::None, true, 0, true}},
        {"vector_reorder", {2, 2, Id::VectorReorder, State::None, true, 0, true}},
        {"invert_matrix", {2, 2, Id::InvertMatrix, State::None, true, 0, true}},
        {"allocate_by_priority", {5, 5, Id::AllocateByPriority, State::None, true, 0, true}},
        {"allocate_available", {3, 3, Id::AllocateAvailable, State::None, true, 0, true}},
        {"alloc_p", {4, 4, Id::AllocP, State::None, true, 0, true}},
        {"marketp", {5, 5, Id::MarketP, State::None, true, 0, true}},
        {"demand_at_price", {3, 3, Id::DemandAtPrice, State::None, true, 0, true}},
        {"supply_at_price", {3, 3, Id::SupplyAtPrice, State::None, true, 0, true}},
        {"active_initial", {2, 2, Id::ActiveInitial, State::None, true, 0, false, activeInitialDependency}},
        {"shift_if_true", {5, 5, Id::ShiftIfTrue, State::ArrayShift, true, 0, false, arrayShiftDependency}},
        {"delay_conveyor", {6, 6, Id::DelayConveyor, State::ConveyorState, true, 0, false, conveyorDependency}},
        {"delay_batch", {6, 6, Id::DelayBatch, State::QueueState, true, 0, false, delayBatchDependency}},
        {"queue_fifo", {5, 5, Id::QueueFifo, State::QueueState, true, 0, false, queueFifoDependency}},
        {"queue_age_average", {2, 2, Id::QueueAgeAverage, State::QueueState, true, 0, false, queueAgeAverageDependency}},
        {"queue_age_oldest", {1, 1, Id::QueueAgeOldest, State::QueueState, true, 0, false, queueAgeOldestDependency}},
        {"queue_age_in_range", {3, 3, Id::QueueAgeInRange, State::QueueState, true, 0, false, queueAgeRangeDependency}},
        {"simultaneous", {2, 2, Id::Simultaneous, State::Simultaneous, true, 0, false, simultaneousDependency}},
        {"find_zero", {9, 9, Id::FindZero, State::FindZero, true, 0, false}},
        {"random_01", {0, 0, Id::Random01, State::None, true}},
        {"random_exponential", {5, 5, Id::RandomExponential, State::None, true}},
        {"random_gamma", {6, 6, Id::RandomGamma, State::None, true}},
        {"random_uniform", {3, 3, Id::RandomUniform, State::None, true}},
        {"random_weibull", {6, 6, Id::RandomWeibull, State::None, true}},
        {"random_binomial", {7, 7, Id::RandomBinomial, State::None, true}},
        {"random_negative_binomial", {5, 5, Id::RandomNegativeBinomial, State::None, true}},
        {"random_normal", {5, 5, Id::RandomNormal, State::None, true}},
        {"random_poisson", {6, 6, Id::RandomPoisson, State::None, true}},
        {"random_beta", {7, 7, Id::RandomBeta, State::None, true}},
        {"random_triangular", {6, 6, Id::RandomTriangular, State::None, true}},
        {"random_lookup", {6, 6, Id::RandomLookup, State::None, true}}
    };
    return signatures;
}

const FunctionSignature *findFunctionSignature(const QString &nameKey)
{
    const auto &signatures = functionSignatures();
    const auto found = signatures.find(nameKey);
    return found == signatures.end() ? nullptr : &found.value();
}

QStringList builtinFunctionNames()
{
    QStringList names;
    const auto &signatures = functionSignatures();
    names.reserve(signatures.size());
    for (QString name : signatures.keys()) {
        if (name == QStringLiteral("random_01"))
            names.push_back(QStringLiteral("RANDOM 0 1"));
        else {
            name.replace(QChar('_'), QChar(' '));
            names.push_back(name.toUpper());
        }
    }
    std::sort(names.begin(), names.end(), [](const QString &left, const QString &right) {
        return QString::localeAwareCompare(left, right) < 0;
    });
    return names;
}

bool isExternalDataFunction(FunctionId id)
{
    return id == FunctionId::GetVdfData || id == FunctionId::GetDirectData;
}

bool isDataQueryFunction(FunctionId id)
{
    switch (id) {
    case FunctionId::GetDataAtTime:
    case FunctionId::GetDataBetweenTimes:
    case FunctionId::GetDataFirstTime:
    case FunctionId::GetDataLastTime:
    case FunctionId::GetDataTotalPoints:
    case FunctionId::GetDataMin:
    case FunctionId::GetDataMax:
    case FunctionId::GetDataMean:
    case FunctionId::GetDataMedian:
    case FunctionId::GetDataStdv:
        return true;
    default:
        return false;
    }
}

} // namespace qds::core
