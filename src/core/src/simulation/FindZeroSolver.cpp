#include "FindZeroSolver.h"

#include "../../../tests/profile/FindZeroProfile.h"

#include <core/MissingValue.h>

#include <Eigen/LU>

#include <algorithm>
#include <cmath>
#include <limits>

namespace qds::core {
namespace {

struct ActiveRange {
    int begin = 0;
    int end = 0;
    int count() const { return end - begin; }
};

ActiveRange activeRange(const FindZeroOptions &options)
{
    const int begin = options.skip > 0 ? options.skip : 0;
    const int end = options.skip < 0 ? options.n + options.skip : options.n;
    return {begin, end};
}

bool finiteResidual(const QVector<double> &values)
{
    for (const double value : values) {
        if (!std::isfinite(value) || isMissingValue(value))
            return false;
    }
    return true;
}

std::optional<ModelIssue> evaluateResidual(void *context, FindZeroResidualCallback evaluate,
    const QVector<double> &x, QVector<double> &residual)
{
    ++qds_find_zero_profile::residualEvaluations;
    const auto issue = evaluate(context, x, residual);
    if (issue)
        return issue;
    if (!finiteResidual(residual))
        return ModelIssue {0, IssueSeverity::Error, "FIND ZERO residual is not finite",
            "find-zero-non-finite", {}};
    return std::nullopt;
}

Eigen::VectorXd scaledResidual(const QVector<double> &residual, const QVector<double> &zs,
    int batchBase, const ActiveRange &range)
{
    Eigen::VectorXd result(range.count());
    for (int index = range.begin; index < range.end; ++index)
        result[index - range.begin] = residual[batchBase + index] * zs[batchBase + index];
    return result;
}

void pointFromX(const QVector<double> &x, const QVector<double> &xs, int batchBase,
    const ActiveRange &range, Eigen::VectorXd &point)
{
    point.resize(range.count());
    for (int index = range.begin; index < range.end; ++index)
        point[index - range.begin] = x[batchBase + index] * xs[batchBase + index];
}

void xFromPoint(const Eigen::VectorXd &point, QVector<double> &x, const QVector<double> &xs,
    int batchBase, const ActiveRange &range)
{
    for (int index = range.begin; index < range.end; ++index)
        x[batchBase + index] = point[index - range.begin] / xs[batchBase + index];
}

bool buildInverseJacobian(void *context, FindZeroResidualCallback evaluate, QVector<double> &x,
    const QVector<double> &xs, const QVector<double> &zs, int batchBase, const ActiveRange &range,
    const Eigen::VectorXd &point, const Eigen::VectorXd &residual, QVector<double> &fullResidual,
    FindZeroWork &work, FindZeroNumericResult &result)
{
    const int count = range.count();
    work.jacobian.resize(count, count);
    for (int column = 0; column < count; ++column) {
        const double step = std::sqrt(std::numeric_limits<double>::epsilon())
            * std::max(1.0, std::abs(point[column]));
        work.candidatePoint = point;
        work.candidatePoint[column] += step;
        xFromPoint(work.candidatePoint, x, xs, batchBase, range);
        if (const auto issue = evaluateResidual(context, evaluate, x, fullResidual)) {
            if (issue->code == "find-zero-non-finite") {
                result.code = issue->code;
                result.message = issue->message;
                return false;
            }
            result.evaluationIssue = issue;
            return false;
        }
        ++qds_find_zero_profile::finiteDifferenceColumns;
        const Eigen::VectorXd changed = scaledResidual(fullResidual, zs, batchBase, range);
        work.jacobian.col(column) = (changed - residual) / step;
    }
    xFromPoint(point, x, xs, batchBase, range);
    if (!work.jacobian.allFinite()) {
        result.code = QStringLiteral("find-zero-non-finite");
        result.message = QStringLiteral("FIND ZERO Jacobian is not finite");
        return false;
    }
    const Eigen::FullPivLU<Eigen::MatrixXd> decomposition(work.jacobian);
    if (!decomposition.isInvertible()) {
        result.code = QStringLiteral("find-zero-singular-jacobian");
        result.message = QStringLiteral("FIND ZERO initial Jacobian is singular");
        return false;
    }
    work.inverseJacobian = decomposition.inverse();
    if (!work.inverseJacobian.allFinite()) {
        result.code = QStringLiteral("find-zero-non-finite");
        result.message = QStringLiteral("FIND ZERO inverse Jacobian is not finite");
        return false;
    }
    return true;
}

FindZeroNumericResult failure(QString code, QString message, int iterations)
{
    FindZeroNumericResult result;
    result.code = std::move(code);
    result.message = std::move(message);
    result.iterations = iterations;
    return result;
}

} // namespace

FindZeroNumericResult solveFindZeroNumeric(void *context, FindZeroResidualCallback evaluate,
    QVector<double> &x, const QVector<double> &xs, const QVector<double> &zs, const QVector<double> &xi,
    int lastSize, const FindZeroOptions &options, FindZeroWork &work)
{
    const ActiveRange range = activeRange(options);
    const int batches = x.size() / lastSize;
    QVector<double> fullResidual(x.size());
    int totalIterations = 0;
    for (int batch = 0; batch < batches; ++batch) {
        const int base = batch * lastSize;
        for (int index = 0; index < lastSize; ++index) {
            if (index >= options.n || index < range.begin || index >= range.end)
                x[base + index] = xi[base + index];
        }
        pointFromX(x, xs, base, range, work.point);
        if (const auto issue = evaluateResidual(context, evaluate, x, fullResidual))
            return {issue, {}, {}, totalIterations};
        work.residual = scaledResidual(fullResidual, zs, base, range);
        if (work.residual.lpNorm<Eigen::Infinity>() <= options.tolerance)
            continue;
        FindZeroNumericResult buildResult;
        if (!buildInverseJacobian(context, evaluate, x, xs, zs, base, range, work.point, work.residual,
                fullResidual, work, buildResult)) {
            buildResult.iterations = totalIterations;
            return buildResult;
        }
        bool converged = false;
        bool rebuilt = false;
        for (int iteration = 0; iteration < options.maximumIterations; ++iteration) {
            work.step = -work.inverseJacobian * work.residual;
            if (!work.step.allFinite())
                return failure(QStringLiteral("find-zero-non-finite"),
                    QStringLiteral("FIND ZERO produced a non-finite step"), totalIterations);
            const double previousNorm = work.residual.lpNorm<Eigen::Infinity>();
            bool accepted = false;
            double alpha = 1.0;
            for (int search = 0; search < 12; ++search) {
                work.candidatePoint = work.point + alpha * work.step;
                xFromPoint(work.candidatePoint, x, xs, base, range);
                if (const auto issue = evaluateResidual(context, evaluate, x, fullResidual)) {
                    if (issue->code == "find-zero-non-finite") {
                        alpha *= 0.5;
                        continue;
                    }
                    return {issue, {}, {}, totalIterations};
                }
                work.candidateResidual = scaledResidual(fullResidual, zs, base, range);
                const double candidateNorm = work.candidateResidual.lpNorm<Eigen::Infinity>();
                if (candidateNorm < previousNorm || candidateNorm <= options.tolerance) {
                    accepted = true;
                    break;
                }
                alpha *= 0.5;
            }
            if (!accepted) {
                xFromPoint(work.point, x, xs, base, range);
                if (rebuilt)
                    return failure(QStringLiteral("find-zero-not-converged"),
                        QStringLiteral("FIND ZERO cannot reduce the residual"), totalIterations);
                FindZeroNumericResult rebuildResult;
                if (!buildInverseJacobian(context, evaluate, x, xs, zs, base, range, work.point,
                        work.residual, fullResidual, work, rebuildResult)) {
                    rebuildResult.iterations = totalIterations;
                    return rebuildResult;
                }
                rebuilt = true;
                continue;
            }
            work.deltaResidual = work.candidateResidual - work.residual;
            work.step = work.candidatePoint - work.point;
            work.projectedResidual = work.inverseJacobian * work.deltaResidual;
            const double denominator = (work.step.transpose() * work.inverseJacobian
                * work.deltaResidual)(0, 0);
            const double scale = std::max(1.0, work.step.norm() * work.projectedResidual.norm());
            if (std::isfinite(denominator)
                && std::abs(denominator) > std::numeric_limits<double>::epsilon() * scale) {
                work.inverseJacobian += ((work.step - work.projectedResidual)
                    * (work.step.transpose() * work.inverseJacobian)) / denominator;
            }
            work.point = work.candidatePoint;
            work.residual = work.candidateResidual;
            ++totalIterations;
            ++qds_find_zero_profile::iterations;
            if (work.residual.lpNorm<Eigen::Infinity>() <= options.tolerance) {
                converged = true;
                break;
            }
            if (!work.inverseJacobian.allFinite()) {
                FindZeroNumericResult rebuildResult;
                if (!buildInverseJacobian(context, evaluate, x, xs, zs, base, range, work.point,
                        work.residual, fullResidual, work, rebuildResult)) {
                    rebuildResult.iterations = totalIterations;
                    return rebuildResult;
                }
                rebuilt = true;
            }
        }
        if (!converged)
            return failure(QStringLiteral("find-zero-not-converged"),
                QStringLiteral("FIND ZERO did not converge within the iteration limit"), totalIterations);
    }
    FindZeroNumericResult result;
    result.iterations = totalIterations;
    return result;
}

} // namespace qds::core
