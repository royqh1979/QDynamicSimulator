#include <core/formula/Function.h>

#include <QHash>

namespace qds::core {

const FunctionSignature *findFunctionSignature(const QString &nameKey)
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
        {"delay", {2, 3, Id::Delay, State::Delay, true}},
        {"delay_fixed", {3, 3, Id::Delay, State::Delay, true}},
        {"delay1", {2, 3, Id::Delay1, State::Delay, true}},
        {"delay1i", {3, 3, Id::Delay1, State::Delay, true}},
        {"delay3", {2, 3, Id::Delay3, State::Delay, true}},
        {"delay3i", {3, 3, Id::Delay3, State::Delay, true}},
        {"delayn", {4, 4, Id::DelayN, State::Delay, true}},
        {"delayp", {2, 2, Id::DelayP, State::Delay, true, 1}},
        {"forcst", {3, 3, Id::Forecast, State::IntegratedState, true}},
        {"forecast", {3, 3, Id::Forecast, State::IntegratedState, true}},
        {"smth1", {2, 3, Id::Smooth, State::Delay, true}},
        {"smth3", {2, 3, Id::Smooth3, State::Delay, true}},
        {"smthn", {4, 4, Id::SmoothN, State::Delay, true}},
        {"smoothi", {3, 3, Id::Smooth, State::Delay, true}},
        {"trend", {3, 3, Id::Trend, State::IntegratedState, true}},
        {"pulse", {2, 3, Id::Pulse, State::None, true}},
        {"vensim_pulse", {2, 2, Id::VensimPulse, State::None, true}},
        {"pulse_train", {4, 4, Id::PulseTrain, State::None, true}},
        {"ramp", {3, 3, Id::Ramp, State::None, true}}, {"step", {2, 2, Id::Step, State::None, true}},
        {"dt", {0, 0, Id::Dt, State::None, true}}, {"starttime", {0, 0, Id::StartTime, State::None, true}},
        {"stoptime", {0, 0, Id::StopTime, State::None, true}}, {"time", {0, 0, Id::Time, State::None, true}},
        {"init", {1, 1, Id::Initial, State::CachedValue, true}},
        {"initial", {1, 1, Id::Initial, State::CachedValue, true}},
        {"reinitial", {1, 1, Id::Reinitial, State::CachedValue, true}},
        {"previous", {2, 2, Id::Previous, State::CachedValue, true}},
        {"self", {0, 0, Id::Self, State::None, false}},
        {"mean", {1, 1, Id::Mean, State::None, true, 0, true}},
        {"rank", {2, 3, Id::Rank, State::None, true, 0, true}},
        {"size", {1, 1, Id::Size, State::None, true, 0, true}},
        {"stddev", {1, 1, Id::Stddev, State::None, true, 0, true}},
        {"sum", {1, 1, Id::Sum, State::None, true, 0, true}},
        {"if_then_else", {3, 3, Id::IfThenElse, State::None, true, 0, true}},
        {"sample_if_true", {3, 3, Id::SampleIfTrue, State::CachedValue, true}},
        {"log", {1, 1, Id::Log, State::None, true, 0, true}},
        {"integ", {2, 2, Id::Integ, State::IntegratedState, true}},
        {"integr", {2, 2, Id::Integ, State::IntegratedState, true}},
        {"smooth", {2, 3, Id::Smooth, State::Delay, true}},
        {"smooth3", {2, 3, Id::Smooth3, State::Delay, true}},
        {"smooth3i", {3, 3, Id::Smooth3, State::Delay, true}},
        {"lookup", {1, 2, Id::Lookup, State::None, false}}
    };
    const auto found = signatures.find(nameKey);
    return found == signatures.end() ? nullptr : &found.value();
}

} // namespace qds::core
