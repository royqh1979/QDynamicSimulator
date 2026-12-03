#pragma once

#include <core/Validation.h>

#include <Eigen/Core>

#include <QVector>

#include <optional>

namespace qds::core {

struct FindZeroOptions {
    int n = 1;
    int skip = 0;
    double tolerance = 1e-3;
    int maximumIterations = 100;
};

struct FindZeroWork {
    Eigen::MatrixXd jacobian;
    Eigen::MatrixXd inverseJacobian;
    Eigen::VectorXd point;
    Eigen::VectorXd residual;
    Eigen::VectorXd candidatePoint;
    Eigen::VectorXd candidateResidual;
    Eigen::VectorXd step;
    Eigen::VectorXd deltaResidual;
    Eigen::VectorXd projectedResidual;
};

struct FindZeroNumericResult {
    std::optional<ModelIssue> evaluationIssue;
    QString code;
    QString message;
    int iterations = 0;
};

using FindZeroResidualCallback = std::optional<ModelIssue> (*)(void *context, const QVector<double> &x,
    QVector<double> &residual);

FindZeroNumericResult solveFindZeroNumeric(void *context, FindZeroResidualCallback evaluate,
    QVector<double> &x, const QVector<double> &xs, const QVector<double> &zs, const QVector<double> &xi,
    int lastSize, const FindZeroOptions &options, FindZeroWork &work);

} // namespace qds::core
