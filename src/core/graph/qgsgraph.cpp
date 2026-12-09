/***************************************************************************
  qgsgraph.cpp
  --------------------------------------
  Date                 : 2011-04-01
  Copyright            : (C) 2010 by Yakushev Sergey
  Email                : YakushevS <at> list.ru
****************************************************************************
*                                                                          *
*   This program is free software; you can redistribute it and/or modify   *
*   it under the terms of the GNU General Public License as published by   *
*   the Free Software Foundation; either version 2 of the License, or      *
*   (at your option) any later version.                                    *
*                                                                          *
***************************************************************************/

#include "qgsgraph.h"

#include "qgsgraphedge.h"
#include "qgsgraphvertex.h"

#include <QSet>

qsizetype QgsGraph::addVertex( const QgsPointXY &pt )
{
  qsizetype idx;
  if ( !mFreeVertices.isEmpty() )
  {
    idx = mFreeVertices.takeLast();
    mVertexPoints[idx] = pt;
    mIncomingEdges[idx].clear();
    mOutgoingEdges[idx].clear();
    mVertexAlive[idx] = 1;
  }
  else
  {
    idx = mVertexPoints.size();
    mVertexPoints.push_back( pt );
    mIncomingEdges.push_back( {} );
    mOutgoingEdges.push_back( {} );
    mVertexAlive.push_back( 1 );
  }

  ++mVertexCount;

  if ( !mPointIndexDirty )
  {
    mPointToVertexId.insert( pt, idx );
  }

  return idx;
}

qsizetype QgsGraph::addEdge( qsizetype fromVertexIdx, qsizetype toVertexIdx, const QVector<QVariant> &strategies )
{
  if ( !hasVertex( fromVertexIdx ) || !hasVertex( toVertexIdx ) )
  {
    Q_ASSERT_X( false, "QgsGraph::addEdge()", "Invalid vertex ID" );
    return -1;
  }

  if ( strategies.size() > mEdgeStrategyValues.size() )
  {
    const qsizetype oldCols = mEdgeStrategyValues.size();
    mEdgeStrategyValues.resize( strategies.size() );
    for ( qsizetype s = oldCols; s < strategies.size(); ++s )
      mEdgeStrategyValues[s].resize( mEdgeFrom.size() );
  }

  qsizetype edgeIdx;
  if ( !mFreeEdges.isEmpty() )
  {
    edgeIdx = mFreeEdges.takeLast();
    mEdgeFrom[edgeIdx] = fromVertexIdx;
    mEdgeTo[edgeIdx] = toVertexIdx;
    for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
      mEdgeStrategyValues[s][edgeIdx] = s < strategies.size() ? strategies[s] : QVariant();
    mEdgeAlive[edgeIdx] = 1;
  }
  else
  {
    edgeIdx = mEdgeFrom.size();
    mEdgeFrom.push_back( fromVertexIdx );
    mEdgeTo.push_back( toVertexIdx );
    for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
      mEdgeStrategyValues[s].push_back( s < strategies.size() ? strategies[s] : QVariant() );
    mEdgeAlive.push_back( 1 );
  }

  ++mEdgeCount;
  mOutgoingEdges[fromVertexIdx].push_back( edgeIdx );
  mIncomingEdges[toVertexIdx].push_back( edgeIdx );
  return edgeIdx;
}

QgsGraphVertex QgsGraph::vertex( qsizetype idx ) const
{
  if ( !hasVertex( idx ) )
  {
    Q_ASSERT_X( false, "QgsGraph::vertex()", "Invalid vertex ID" );
    return QgsGraphVertex();
  }
  QgsGraphVertex res = QgsGraphVertex( mVertexPoints[idx], idx );
  res.mIncomingEdges = mIncomingEdges[idx];
  res.mOutgoingEdges = mOutgoingEdges[idx];
  return res;
}

void QgsGraph::removeVertex( qsizetype index )
{
  if ( !hasVertex( index ) )
    return;

  // Move edge lists out before clearing
  const QgsGraphEdgeIds incoming = std::move( mIncomingEdges[index] );
  const QgsGraphEdgeIds outgoing = std::move( mOutgoingEdges[index] );
  mIncomingEdges[index].clear();
  mOutgoingEdges[index].clear();

  mVertexAlive[index] = 0;
  mFreeVertices.push_back( index );
  --mVertexCount;

  auto eraseIncidentEdge = [this, index]( qsizetype edgeId ) {
    if ( !hasEdge( edgeId ) )
      return;

    const qsizetype fromV = mEdgeFrom[edgeId];
    const qsizetype toV = mEdgeTo[edgeId];

    if ( fromV != index && hasVertex( fromV ) )
      mOutgoingEdges[fromV].removeOne( edgeId );
    if ( toV != index && hasVertex( toV ) )
      mIncomingEdges[toV].removeOne( edgeId );

    for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
      mEdgeStrategyValues[s][edgeId] = QVariant();
    mEdgeAlive[edgeId] = 0;
    mFreeEdges.push_back( edgeId );
    --mEdgeCount;
  };

  for ( qsizetype edgeId : incoming )
    eraseIncidentEdge( edgeId );
  for ( qsizetype edgeId : outgoing )
    eraseIncidentEdge( edgeId );
  mPointIndexDirty = true;
}

QgsGraphEdge QgsGraph::edge( qsizetype idx ) const
{
  if ( !hasEdge( idx ) )
  {
    Q_ASSERT_X( false, "QgsGraph::edge()", "Invalid edge ID" );
    return QgsGraphEdge();
  }
  QgsGraphEdge res( idx, mEdgeFrom[idx], mEdgeTo[idx] );
  res.mStrategies.resize( mEdgeStrategyValues.size() );
  for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
    res.mStrategies[s] = mEdgeStrategyValues[s][idx];
  return res;
}

void QgsGraph::removeEdge( qsizetype index )
{
  if ( !hasEdge( index ) )
    return;

  const qsizetype fromV = mEdgeFrom[index];
  const qsizetype toV = mEdgeTo[index];

  for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
    mEdgeStrategyValues[s][index] = QVariant();
  mEdgeAlive[index] = 0;
  mFreeEdges.push_back( index );
  --mEdgeCount;

  auto cleanupVertexIfOrphaned = [this]( qsizetype v ) {
    if ( hasVertex( v ) && mOutgoingEdges[v].isEmpty() && mIncomingEdges[v].isEmpty() )
    {
      mVertexAlive[v] = 0;
      mFreeVertices.push_back( v );
      --mVertexCount;
      mPointIndexDirty = true;
    }
  };

  if ( hasVertex( fromV ) )
    mOutgoingEdges[fromV].removeOne( index );
  if ( hasVertex( toV ) )
    mIncomingEdges[toV].removeOne( index );

  cleanupVertexIfOrphaned( fromV );
  if ( toV != fromV )
    cleanupVertexIfOrphaned( toV );
}

qsizetype QgsGraph::vertexCount() const
{
  return mVertexCount;
}

qsizetype QgsGraph::edgeCount() const
{
  return mEdgeCount;
}

qsizetype QgsGraph::findVertex( const QgsPointXY &pt ) const
{
  if ( mPointIndexDirty )
  {
    mPointToVertexId.clear();
    mPointToVertexId.reserve( mVertexCount );
    for ( qsizetype i = 0; i < mVertexAlive.size(); ++i )
    {
      if ( mVertexAlive[i] )
        mPointToVertexId.insert( mVertexPoints[i], i );
    }
    mPointIndexDirty = false;
  }
  return mPointToVertexId.value( pt, -1 );
}

bool QgsGraph::hasVertex( qsizetype index ) const
{
  return index >= 0 && index < mVertexAlive.size() && mVertexAlive[index];
}

bool QgsGraph::splitEdge( qsizetype edgeIdx, double fraction, qsizetype &newVertex, qsizetype &firstNewEdge, qsizetype &secondNewEdge, bool splitOpposite )
{
  if ( !hasEdge( edgeIdx ) )
    return false;

  const qsizetype fromIdx = mEdgeFrom[edgeIdx];
  const qsizetype toIdx = mEdgeTo[edgeIdx];
  if ( !hasVertex( fromIdx ) || !hasVertex( toIdx ) )
    return false;

  const double f1 = std::clamp( fraction, 0.0, 1.0 );
  const double f2 = 1.0 - f1;
  const QgsPointXY &fromPt = mVertexPoints[fromIdx];
  const QgsPointXY &toPt = mVertexPoints[toIdx];
  const QgsPointXY splitPt( fromPt.x() + f1 * ( toPt.x() - fromPt.x() ), fromPt.y() + f1 * ( toPt.y() - fromPt.y() ) );

  const qsizetype oppositeEdgeIdx = splitOpposite ? findOppositeEdge( edgeIdx ) : -1;

  auto scaleStrategies = []( const QVector<QVariant> &strategies, double factor ) -> QVector<QVariant> {
    QVector<QVariant> scaled;
    scaled.reserve( strategies.size() );
    for ( const QVariant &val : strategies )
    {
      if ( val.isValid() && val.canConvert<double>() )
        scaled.push_back( val.toDouble() * factor );
      else
        scaled.push_back( val );
    }
    return scaled;
  };

  newVertex = addVertex( splitPt );
  QVector<QVariant> edgeStrategies( mEdgeStrategyValues.size() );
  for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
  {
    edgeStrategies[s] = std::move( mEdgeStrategyValues[s][edgeIdx] );
    mEdgeStrategyValues[s][edgeIdx] = QVariant();
  }

  // Detach old edge without triggering orphan vertex removal
  mOutgoingEdges[fromIdx].removeOne( edgeIdx );
  mIncomingEdges[toIdx].removeOne( edgeIdx );
  mEdgeAlive[edgeIdx] = 0;
  mFreeEdges.push_back( edgeIdx );
  --mEdgeCount;

  firstNewEdge = addEdge( fromIdx, newVertex, scaleStrategies( edgeStrategies, f1 ) );
  secondNewEdge = addEdge( newVertex, toIdx, scaleStrategies( edgeStrategies, f2 ) );

  if ( oppositeEdgeIdx != -1 && hasEdge( oppositeEdgeIdx ) )
  {
    QVector<QVariant> oppStrategies( mEdgeStrategyValues.size() );
    for ( qsizetype s = 0; s < mEdgeStrategyValues.size(); ++s )
    {
      oppStrategies[s] = std::move( mEdgeStrategyValues[s][oppositeEdgeIdx] );
      mEdgeStrategyValues[s][oppositeEdgeIdx] = QVariant();
    }
    mOutgoingEdges[toIdx].removeOne( oppositeEdgeIdx );
    mIncomingEdges[fromIdx].removeOne( oppositeEdgeIdx );
    mEdgeAlive[oppositeEdgeIdx] = 0;
    mFreeEdges.push_back( oppositeEdgeIdx );
    --mEdgeCount;

    addEdge( toIdx, newVertex, scaleStrategies( oppStrategies, f2 ) );
    addEdge( newVertex, fromIdx, scaleStrategies( oppStrategies, f1 ) );
  }

  return true;
}

bool QgsGraph::hasEdge( qsizetype index ) const
{
  return index >= 0 && index < mEdgeAlive.size() && mEdgeAlive[index];
}

qsizetype QgsGraph::findOppositeEdge( qsizetype index ) const
{
  if ( !hasEdge( index ) )
    return -1;

  const qsizetype fromV = mEdgeFrom[index];
  const qsizetype toV = mEdgeTo[index];
  if ( !hasVertex( toV ) )
    return -1;

  for ( qsizetype candidate : mOutgoingEdges[toV] )
  {
    if ( mEdgeTo[candidate] == fromV )
      return candidate;
  }
  return -1;
}
